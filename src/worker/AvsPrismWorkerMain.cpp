#include "avs/AvsLibrary.h"
#include "engine/InProcessSession.h"
#include "engine/WorkerIpc.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <objbase.h>
#include <windows.h>
#endif

namespace {

using namespace avsprism;
using namespace avsprism::engine;

std::filesystem::path utf8ToPath(std::string_view s) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

#ifdef _WIN32
struct ScopedCom {
    bool ok = false;
    ScopedCom() noexcept { ok = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); }
    ~ScopedCom() noexcept {
        if (ok) CoUninitialize();
    }
};

int runWorker(const std::wstring& pipe_name, const std::wstring& shm_prefix,
              const std::filesystem::path& avs_dll_path) {
    // Suppress Windows Error Reporting / fault dialogs so fatal plugin crashes terminate
    // cleanly and allow the host UI to auto-respawn immediately without user interruption.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

    ScopedCom com_guard;

    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 100; ++attempt) {
        pipe = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
            break;
        }
        if (GetLastError() == ERROR_PIPE_BUSY) {
            WaitNamedPipeW(pipe_name.c_str(), 100);
        } else {
            Sleep(10);
        }
    }
    if (pipe == INVALID_HANDLE_VALUE) {
        return 2;
    }

    std::shared_ptr<avs::AvsLibrary> lib;
    std::string load_error;
    auto lib_res = avs_dll_path.empty() ? avs::AvsLibrary::load() : avs::AvsLibrary::load(avs_dll_path);
    if (lib_res.has_value()) {
        lib = *lib_res;
    } else {
        load_error = lib_res.error();
    }

    InProcessSession session(lib);
    ipc::SharedMemoryRing shm_ring;

    auto sendError = [&](const avs::ScriptError& err) -> bool {
        ipc::BinaryWriter w;
        ipc::writeScriptError(w, err);
        return ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseError, w.data()).has_value();
    };

    bool running = true;
    while (running) {
        auto req = ipc::recvPipeMessage(pipe);
        if (!req.has_value()) {
            break;
        }
        const ipc::MsgType type = req->first;
        ipc::BinaryReader r(req->second);

        switch (type) {
            case ipc::MsgType::Hello: {
                ipc::BinaryWriter w;
                w.writeU32(GetCurrentProcessId());
                w.writeBool(lib != nullptr);
                w.writeString(load_error);
                if (!ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, w.data()).has_value()) {
                    running = false;
                }
                break;
            }
            case ipc::MsgType::SetConfig: {
                int mem_mb = 0;
                std::uint32_t dir_count = 0;
                if (!r.readI32(mem_mb) || !r.readU32(dir_count) || dir_count > 1024) {
                    running = sendError(avs::ScriptError{.message = "Malformed SetConfig"});
                    break;
                }
                std::vector<std::filesystem::path> dirs;
                dirs.reserve(dir_count);
                bool ok = true;
                for (std::uint32_t i = 0; i < dir_count; ++i) {
                    std::string s;
                    if (!r.readString(s)) {
                        ok = false;
                        break;
                    }
                    dirs.push_back(utf8ToPath(s));
                }
                if (!ok) {
                    running = sendError(avs::ScriptError{.message = "Malformed autoload directory"});
                    break;
                }
                session.setAutoloadDirs(std::move(dirs));
                session.setMemoryMaxMb(mem_mb);
                running = ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, {}).has_value();
                break;
            }
            case ipc::MsgType::CompileScript: {
                std::uint64_t rev = 0;
                std::string script_utf8;
                std::string path_utf8;
                if (!r.readU64(rev) || !r.readString(script_utf8) || !r.readString(path_utf8)) {
                    running = sendError(avs::ScriptError{.message = "Malformed CompileScript"});
                    break;
                }
                auto res = session.compileScript(script_utf8, utf8ToPath(path_utf8), rev);
                if (!res.has_value()) {
                    running = sendError(res.error());
                    break;
                }
                ipc::BinaryWriter w;
                ipc::writeCompileOutcome(w, *res);
                running = ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, w.data()).has_value();
                break;
            }
            case ipc::MsgType::DecodeFrame: {
                int frame_no = 0;
                std::uint64_t rev = 0;
                if (!r.readI32(frame_no) || !r.readU64(rev)) {
                    running = sendError(avs::ScriptError{.message = "Malformed DecodeFrame"});
                    break;
                }
                auto res = session.decodeFrame(frame_no, rev);
                if (!res.has_value() || !(*res)) {
                    running = sendError(res.has_value()
                                            ? avs::ScriptError{.message = "Null frame decoded"}
                                            : res.error());
                    break;
                }
                const auto& fb = **res;
                const std::size_t storage_bytes = fb.storage.size();
                if (auto cap = shm_ring.ensureProducerCapacity(shm_prefix, storage_bytes);
                    !cap.has_value()) {
                    running = sendError(avs::ScriptError{.message = cap.error()});
                    break;
                }
                const std::uint32_t slot_idx = shm_ring.nextSlotIndex();
                if (storage_bytes > 0) {
                    std::memcpy(shm_ring.mutableSlot(slot_idx), fb.storage.data(), storage_bytes);
                }

                ipc::DecodeFrameMeta meta;
                meta.frame_number = fb.frame_number;
                meta.revision = fb.revision;
                meta.width = fb.width;
                meta.height = fb.height;
                meta.pixel_type = fb.format.avs_pixel_type;
                meta.planes = fb.planes;
                meta.shm_epoch = shm_ring.epoch();
                meta.slot_index = slot_idx;
                meta.shm_slot_bytes = shm_ring.slotBytes();
                meta.storage_bytes = storage_bytes;
                meta.properties = fb.properties;

                ipc::BinaryWriter w;
                ipc::writeDecodeFrameMeta(w, meta);
                running = ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, w.data()).has_value();
                break;
            }
            case ipc::MsgType::ReadAudio: {
                std::int64_t start_sample = 0;
                std::int64_t sample_count = 0;
                std::uint64_t byte_count = 0;
                if (!r.readI64(start_sample) || !r.readI64(sample_count) ||
                    !r.readU64(byte_count)) {
                    running = sendError(avs::ScriptError{.message = "Malformed ReadAudio"});
                    break;
                }
                if (auto cap = shm_ring.ensureProducerCapacity(
                        shm_prefix, static_cast<std::size_t>(byte_count));
                    !cap.has_value()) {
                    running = sendError(avs::ScriptError{.message = cap.error()});
                    break;
                }
                const std::uint32_t slot_idx = shm_ring.nextSlotIndex();
                auto res = session.readAudio(shm_ring.mutableSlot(slot_idx), start_sample,
                                             sample_count);
                if (!res.has_value()) {
                    running = sendError(res.error());
                    break;
                }
                ipc::BinaryWriter w;
                w.writeU32(shm_ring.epoch());
                w.writeU32(slot_idx);
                w.writeU64(shm_ring.slotBytes());
                w.writeU64(byte_count);
                running = ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, w.data()).has_value();
                break;
            }
            case ipc::MsgType::DumpFilterGraph: {
                int mode = 0;
                if (!r.readI32(mode)) {
                    running = sendError(avs::ScriptError{.message = "Malformed DumpFilterGraph"});
                    break;
                }
                auto res = session.dumpFilterGraph(mode);
                if (!res.has_value()) {
                    running = sendError(res.error());
                    break;
                }
                ipc::BinaryWriter w;
                w.writeString(*res);
                running = ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, w.data()).has_value();
                break;
            }
            case ipc::MsgType::Reset: {
                session.reset();
                running = ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, {}).has_value();
                break;
            }
            case ipc::MsgType::Shutdown: {
                session.reset();
                (void)ipc::sendPipeMessage(pipe, ipc::MsgType::ResponseOk, {});
                running = false;
                break;
            }
            default: {
                running = sendError(avs::ScriptError{.message = "Unknown IPC message type"});
                break;
            }
        }
    }

    session.reset();
    shm_ring.close();
    CloseHandle(pipe);
    return 0;
}
#endif

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
    std::wstring pipe_name;
    std::wstring shm_prefix;
    std::filesystem::path avs_dll;

    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg(argv[i]);
        if (arg == L"--pipe" && i + 1 < argc) {
            pipe_name = argv[++i];
        } else if (arg == L"--shm" && i + 1 < argc) {
            shm_prefix = argv[++i];
        } else if (arg == L"--avs-dll" && i + 1 < argc) {
            avs_dll = argv[++i];
        }
    }
    if (pipe_name.empty() || shm_prefix.empty()) {
        return 1;
    }
    return runWorker(pipe_name, shm_prefix, avs_dll);
}
#else
int main() {
    return 1;
}
#endif
