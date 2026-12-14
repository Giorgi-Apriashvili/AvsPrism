#include "engine/WorkerIpc.h"

#include <algorithm>
#include <format>

namespace avsprism::engine::ipc {

#ifdef _WIN32

namespace {

std::size_t alignUp(std::size_t value, std::size_t alignment) noexcept {
    return (value + alignment - 1) & ~(alignment - 1);
}

std::expected<void, PipeIoError> writeAllPipe(HANDLE pipe, const std::uint8_t* ptr,
                                              std::size_t bytes) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ev == nullptr) {
        return std::unexpected(PipeIoError{GetLastError(), "CreateEventW failed for pipe write"});
    }
    struct EvGuard {
        HANDLE h;
        ~EvGuard() { CloseHandle(h); }
    } guard{ev};

    std::size_t done = 0;
    while (done < bytes) {
        ResetEvent(ev);
        OVERLAPPED ov{};
        ov.hEvent = ev;
        const DWORD chunk =
            static_cast<DWORD>(std::min<std::size_t>(bytes - done, 1024ULL * 1024ULL));
        DWORD written = 0;
        BOOL ok = WriteFile(pipe, ptr + done, chunk, &written, &ov);
        if (!ok) {
            const DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                if (!GetOverlappedResult(pipe, &ov, &written, TRUE)) {
                    const DWORD ov_err = GetLastError();
                    return std::unexpected(PipeIoError{
                        ov_err, std::format("Named pipe WriteFile failed (Win32={})", ov_err)});
                }
            } else {
                return std::unexpected(
                    PipeIoError{err, std::format("Named pipe WriteFile failed (Win32={})", err)});
            }
        }
        if (written == 0) {
            return std::unexpected(
                PipeIoError{ERROR_BROKEN_PIPE, "Named pipe WriteFile wrote 0 bytes"});
        }
        done += written;
    }
    return {};
}

std::expected<void, PipeIoError> readAllPipe(HANDLE pipe, std::uint8_t* ptr, std::size_t bytes) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ev == nullptr) {
        return std::unexpected(PipeIoError{GetLastError(), "CreateEventW failed for pipe read"});
    }
    struct EvGuard {
        HANDLE h;
        ~EvGuard() { CloseHandle(h); }
    } guard{ev};

    std::size_t done = 0;
    while (done < bytes) {
        ResetEvent(ev);
        OVERLAPPED ov{};
        ov.hEvent = ev;
        const DWORD chunk =
            static_cast<DWORD>(std::min<std::size_t>(bytes - done, 1024ULL * 1024ULL));
        DWORD got = 0;
        BOOL ok = ReadFile(pipe, ptr + done, chunk, &got, &ov);
        if (!ok) {
            const DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                if (!GetOverlappedResult(pipe, &ov, &got, TRUE)) {
                    const DWORD ov_err = GetLastError();
                    return std::unexpected(PipeIoError{
                        ov_err, std::format("Named pipe ReadFile failed (Win32={})", ov_err)});
                }
            } else {
                return std::unexpected(
                    PipeIoError{err, std::format("Named pipe ReadFile failed (Win32={})", err)});
            }
        }
        if (got == 0) {
            return std::unexpected(
                PipeIoError{ERROR_BROKEN_PIPE, "Named pipe ReadFile reached EOF"});
        }
        done += got;
    }
    return {};
}

}  // namespace

std::expected<void, PipeIoError> sendPipeMessage(HANDLE pipe, MsgType type,
                                                 std::span<const std::uint8_t> payload) {
    if (pipe == nullptr || pipe == INVALID_HANDLE_VALUE) {
        return std::unexpected(PipeIoError{ERROR_INVALID_HANDLE, "Invalid pipe handle"});
    }
    if (payload.size() > kMaxControlPayloadBytes) {
        return std::unexpected(
            PipeIoError{ERROR_INSUFFICIENT_BUFFER, "IPC payload exceeds protocol limit"});
    }
    FrameHeader hdr{};
    hdr.magic = kFrameMagic;
    hdr.type = static_cast<std::uint16_t>(type);
    hdr.version = kProtocolVersion;
    hdr.payload_bytes = static_cast<std::uint32_t>(payload.size());
    if (auto r = writeAllPipe(pipe, reinterpret_cast<const std::uint8_t*>(&hdr), sizeof(hdr));
        !r.has_value()) {
        return r;
    }
    if (!payload.empty()) {
        return writeAllPipe(pipe, payload.data(), payload.size());
    }
    return {};
}

std::expected<std::pair<MsgType, std::vector<std::uint8_t>>, PipeIoError> recvPipeMessage(
    HANDLE pipe) {
    if (pipe == nullptr || pipe == INVALID_HANDLE_VALUE) {
        return std::unexpected(PipeIoError{ERROR_INVALID_HANDLE, "Invalid pipe handle"});
    }
    FrameHeader hdr{};
    if (auto r = readAllPipe(pipe, reinterpret_cast<std::uint8_t*>(&hdr), sizeof(hdr));
        !r.has_value()) {
        return std::unexpected(r.error());
    }
    if (hdr.magic != kFrameMagic || hdr.version != kProtocolVersion) {
        return std::unexpected(
            PipeIoError{ERROR_INVALID_DATA, "Invalid IPC frame magic or protocol version"});
    }
    if (hdr.payload_bytes > kMaxControlPayloadBytes) {
        return std::unexpected(
            PipeIoError{ERROR_INVALID_DATA, "Incoming IPC payload exceeds protocol limit"});
    }
    std::vector<std::uint8_t> payload(hdr.payload_bytes);
    if (hdr.payload_bytes > 0) {
        if (auto r = readAllPipe(pipe, payload.data(), payload.size()); !r.has_value()) {
            return std::unexpected(r.error());
        }
    }
    return std::make_pair(static_cast<MsgType>(hdr.type), std::move(payload));
}

SharedMemoryRing::~SharedMemoryRing() {
    close();
}

void SharedMemoryRing::close() noexcept {
    if (view_ != nullptr) {
        UnmapViewOfFile(view_);
        view_ = nullptr;
    }
    if (mapping_ != nullptr) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }
    total_bytes_ = 0;
    slot_bytes_ = 0;
}

std::wstring SharedMemoryRing::mappingName(const std::wstring& prefix, std::uint32_t epoch) {
    return prefix + L"_e" + std::to_wstring(epoch);
}

std::expected<void, std::string> SharedMemoryRing::ensureProducerCapacity(
    const std::wstring& name_prefix, std::size_t min_slot_bytes) {
    const std::size_t req = std::max<std::size_t>(alignUp(min_slot_bytes, kShmSlotAlignment),
                                                  4ULL * 1024ULL * 1024ULL);
    if (mapping_ != nullptr && view_ != nullptr && current_prefix_ == name_prefix &&
        slot_bytes_ >= req) {
        return {};
    }

    const std::uint32_t next_epoch = epoch_ + 1;
    const std::size_t new_slot = std::max(req, slot_bytes_ * 2);
    const std::size_t new_total = new_slot * kShmSlotCount;
    const std::wstring full_name = mappingName(name_prefix, next_epoch);

    const DWORD hi = static_cast<DWORD>((static_cast<std::uint64_t>(new_total) >> 32) & 0xFFFFFFFFu);
    const DWORD lo = static_cast<DWORD>(static_cast<std::uint64_t>(new_total) & 0xFFFFFFFFu);
    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, hi, lo,
                                  full_name.c_str());
    if (h == nullptr) {
        return std::unexpected(
            std::format("CreateFileMappingW failed (Win32={})", GetLastError()));
    }
    auto* v = static_cast<std::uint8_t*>(MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, new_total));
    if (v == nullptr) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        return std::unexpected(std::format("MapViewOfFile failed (Win32={})", err));
    }

    close();
    mapping_ = h;
    view_ = v;
    total_bytes_ = new_total;
    slot_bytes_ = new_slot;
    epoch_ = next_epoch;
    current_prefix_ = name_prefix;
    return {};
}

std::expected<void, std::string> SharedMemoryRing::openConsumerEpoch(
    const std::wstring& name_prefix, std::uint32_t epoch, std::size_t slot_bytes) {
    if (mapping_ != nullptr && view_ != nullptr && current_prefix_ == name_prefix &&
        epoch_ == epoch && slot_bytes_ >= slot_bytes) {
        return {};
    }
    if (epoch == 0 || slot_bytes == 0) {
        return std::unexpected("Invalid shared memory ring epoch or slot size");
    }

    const std::wstring full_name = mappingName(name_prefix, epoch);
    HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, full_name.c_str());
    if (h == nullptr) {
        return std::unexpected(std::format("OpenFileMappingW failed (Win32={})", GetLastError()));
    }
    auto* v = static_cast<std::uint8_t*>(MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0));
    if (v == nullptr) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        return std::unexpected(std::format("MapViewOfFile(READ) failed (Win32={})", err));
    }

    MEMORY_BASIC_INFORMATION mbi{};
    const std::size_t mapped_size =
        (VirtualQuery(v, &mbi, sizeof(mbi)) == sizeof(mbi)) ? mbi.RegionSize : 0;
    const std::size_t required = slot_bytes * kShmSlotCount;
    if (mapped_size < required) {
        UnmapViewOfFile(v);
        CloseHandle(h);
        return std::unexpected("Shared memory ring mapping smaller than expected slot layout");
    }

    close();
    mapping_ = h;
    view_ = v;
    total_bytes_ = mapped_size;
    slot_bytes_ = slot_bytes;
    epoch_ = epoch;
    current_prefix_ = name_prefix;
    return {};
}

std::uint8_t* SharedMemoryRing::mutableSlot(std::uint32_t slot_index) noexcept {
    if (view_ == nullptr || slot_index >= kShmSlotCount) return nullptr;
    return view_ + static_cast<std::size_t>(slot_index) * slot_bytes_;
}

const std::uint8_t* SharedMemoryRing::slot(std::uint32_t slot_index) const noexcept {
    if (view_ == nullptr || slot_index >= kShmSlotCount) return nullptr;
    return view_ + static_cast<std::size_t>(slot_index) * slot_bytes_;
}

#endif

}  // namespace avsprism::engine::ipc
