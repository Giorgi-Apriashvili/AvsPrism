#include "engine/OutOfProcessSession.h"

#include <atomic>
#include <format>

namespace avsprism::engine {

namespace {

std::atomic<std::uint64_t> g_worker_nonce{1};

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string describeNtStatus(std::uint32_t code) {
    switch (code) {
        case 0xC0000005u: return "Access Violation (0xC0000005)";
        case 0xC0000409u: return "Stack Buffer Overrun / Fatal Abort (0xC0000409)";
        case 0xC0000374u: return "Heap Corruption (0xC0000374)";
        case 0xC00000FDu: return "Stack Overflow (0xC00000FD)";
        case 0xC000001Du: return "Illegal Instruction (0xC000001D)";
        case 0xC0000094u: return "Integer Divide-by-Zero (0xC0000094)";
        default: return std::format("Exit code 0x{:08X}", code);
    }
}

#ifdef _WIN32
std::wstring quoteArg(const std::wstring& s) {
    std::wstring out = L"\"";
    for (wchar_t ch : s) {
        if (ch == L'"') out += L"\\\"";
        else out += ch;
    }
    out += L'"';
    return out;
}
#endif

}  // namespace

OutOfProcessSession::OutOfProcessSession(OutOfProcessSessionConfig config)
    : config_(std::move(config)), auto_respawn_(config_.auto_respawn) {}

OutOfProcessSession::~OutOfProcessSession() {
    shutdownWorker(/*graceful=*/true);
#ifdef _WIN32
    if (job_ != nullptr) {
        CloseHandle(job_);
        job_ = nullptr;
    }
#endif
}

std::filesystem::path OutOfProcessSession::defaultWorkerExecutablePath() {
#ifdef _WIN32
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) {
            return L"AvsPrismWorker.exe";
        }
        if (n < buf.size() - 1) {
            buf.resize(n);
            break;
        }
        buf.resize(buf.size() * 2);
    }
    const std::filesystem::path exe_dir = std::filesystem::path(buf).parent_path();
    std::error_code ec;
    const auto beside = exe_dir / L"AvsPrismWorker.exe";
    if (std::filesystem::exists(beside, ec)) {
        return beside;
    }
    const auto parent_candidate = exe_dir.parent_path() / L"AvsPrismWorker.exe";
    if (std::filesystem::exists(parent_candidate, ec)) {
        return parent_candidate;
    }
    return beside;
#else
    return "AvsPrismWorker";
#endif
}

bool OutOfProcessSession::isWorkerAlive() const noexcept {
#ifdef _WIN32
    if (process_ == nullptr || pipe_ == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD code = 0;
    return GetExitCodeProcess(process_, &code) != 0 && code == STILL_ACTIVE;
#else
    return false;
#endif
}

void OutOfProcessSession::setAutoloadDirs(std::vector<std::filesystem::path> dirs) {
    autoload_dirs_ = std::move(dirs);
    config_dirty_ = true;
}

void OutOfProcessSession::setMemoryMaxMb(int megabytes) {
    memory_max_mb_ = megabytes;
    config_dirty_ = true;
    if (isWorkerAlive()) {
        (void)pushConfigToWorker();
    }
}

std::expected<void, std::string> OutOfProcessSession::respawnWorker() {
    shutdownWorker(/*graceful=*/false);
    {
        std::scoped_lock lock(info_mutex_);
        cached_info_.reset();
    }
    active_revision_ = 0;
    return spawnWorkerLocked();
}

std::expected<void, std::string> OutOfProcessSession::ensureWorkerStarted() {
    if (isWorkerAlive()) {
        return {};
    }
    return spawnWorkerLocked();
}

std::expected<void, std::string> OutOfProcessSession::spawnWorkerLocked() {
#ifdef _WIN32
    aborting_.store(false, std::memory_order_release);
    shutdownWorker(/*graceful=*/false);

    if (job_ == nullptr) {
        job_ = CreateJobObjectW(nullptr, nullptr);
        if (job_ != nullptr) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
            jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
        }
    }

    const std::filesystem::path worker_path =
        config_.worker_exe_path.empty() ? defaultWorkerExecutablePath() : config_.worker_exe_path;
    std::error_code ec;
    if (!std::filesystem::exists(worker_path, ec)) {
        return std::unexpected(
            std::format("AvsPrismWorker executable not found: {}", pathToUtf8(worker_path)));
    }

    const DWORD host_pid = GetCurrentProcessId();
    const std::uint64_t nonce = g_worker_nonce.fetch_add(1, std::memory_order_relaxed);
    const std::wstring pipe_name =
        std::format(L"\\\\.\\pipe\\AvsPrismWorker_{}_{}", host_pid, nonce);
    shm_prefix_ = std::format(L"Local\\AvsPrismShm_{}_{}", host_pid, nonce);

    HANDLE pipe = CreateNamedPipeW(
        pipe_name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 256 * 1024, 256 * 1024, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        return std::unexpected(std::format("CreateNamedPipeW failed (Win32={})", GetLastError()));
    }

    HANDLE connect_ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (connect_ev == nullptr) {
        CloseHandle(pipe);
        return std::unexpected("CreateEventW failed for worker pipe connect");
    }
    OVERLAPPED connect_ov{};
    connect_ov.hEvent = connect_ev;
    BOOL connected_now = ConnectNamedPipe(pipe, &connect_ov);
    DWORD conn_err = connected_now ? ERROR_SUCCESS : GetLastError();
    if (!connected_now && conn_err != ERROR_IO_PENDING && conn_err != ERROR_PIPE_CONNECTED) {
        CloseHandle(connect_ev);
        CloseHandle(pipe);
        return std::unexpected(std::format("ConnectNamedPipe failed (Win32={})", conn_err));
    }

    std::wstring cmdline = quoteArg(worker_path.wstring()) + L" --pipe " + quoteArg(pipe_name) +
                           L" --shm " + quoteArg(shm_prefix_);
    if (!config_.avs_dll_path.empty()) {
        cmdline += L" --avs-dll " + quoteArg(config_.avs_dll_path.wstring());
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(worker_path.c_str(), cmdline.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        const DWORD err = GetLastError();
        CancelIo(pipe);
        CloseHandle(connect_ev);
        CloseHandle(pipe);
        return std::unexpected(
            std::format("Failed to spawn AvsPrismWorker.exe (Win32={})", err));
    }
    CloseHandle(pi.hThread);
    if (job_ != nullptr) {
        AssignProcessToJobObject(job_, pi.hProcess);
    }

    if (!connected_now && conn_err == ERROR_IO_PENDING) {
        HANDLE waiters[2] = {connect_ev, pi.hProcess};
        const DWORD w = WaitForMultipleObjects(2, waiters, FALSE, 10000);
        if (w != WAIT_OBJECT_0) {
            CancelIo(pipe);
            DWORD code = 0;
            GetExitCodeProcess(pi.hProcess, &code);
            TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hProcess);
            CloseHandle(connect_ev);
            CloseHandle(pipe);
            return std::unexpected(
                w == WAIT_OBJECT_0 + 1
                    ? std::format("AvsPrismWorker exited during startup ({})",
                                  describeNtStatus(code))
                    : "Timed out waiting for AvsPrismWorker pipe handshake");
        }
    }
    CloseHandle(connect_ev);

    process_ = pi.hProcess;
    {
        std::scoped_lock plock(pipe_handle_mutex_);
        pipe_ = pipe;
    }
    worker_pid_.store(pi.dwProcessId, std::memory_order_release);
    config_dirty_ = true;

    // Hello handshake confirms AviSynth+ loaded cleanly inside the isolated worker.
    if (auto sr = ipc::sendPipeMessage(pipe_, ipc::MsgType::Hello, {}); !sr.has_value()) {
        const std::string err = sr.error().message;
        shutdownWorker(false);
        return std::unexpected(err);
    }
    auto rr = ipc::recvPipeMessage(pipe_);
    if (!rr.has_value()) {
        const std::string err = rr.error().message;
        shutdownWorker(false);
        return std::unexpected(err);
    }
    ipc::BinaryReader br(rr->second);
    std::uint32_t reported_pid = 0;
    bool avs_ok = false;
    std::string avs_err;
    if (rr->first != ipc::MsgType::ResponseOk || !br.readU32(reported_pid) ||
        !br.readBool(avs_ok) || !br.readString(avs_err)) {
        shutdownWorker(false);
        return std::unexpected("Malformed Hello response from AvsPrismWorker");
    }
    if (!avs_ok) {
        shutdownWorker(true);
        return std::unexpected(avs_err.empty() ? "AviSynth.dll failed to load in worker" : avs_err);
    }
    return pushConfigToWorker();
#else
    return std::unexpected("Out-of-process worker isolation is Windows-only");
#endif
}

std::expected<void, std::string> OutOfProcessSession::pushConfigToWorker() {
#ifdef _WIN32
    if (!isWorkerAlive()) {
        return std::unexpected("Worker process is not running");
    }
    ipc::BinaryWriter w;
    w.writeI32(memory_max_mb_);
    w.writeU32(static_cast<std::uint32_t>(autoload_dirs_.size()));
    for (const auto& d : autoload_dirs_) {
        w.writeString(pathToUtf8(d));
    }
    if (auto sr = ipc::sendPipeMessage(pipe_, ipc::MsgType::SetConfig, w.data()); !sr.has_value()) {
        return std::unexpected(sr.error().message);
    }
    auto rr = ipc::recvPipeMessage(pipe_);
    if (!rr.has_value()) {
        return std::unexpected(rr.error().message);
    }
    if (rr->first != ipc::MsgType::ResponseOk) {
        return std::unexpected("Worker rejected SetConfig");
    }
    config_dirty_ = false;
    return {};
#else
    return std::unexpected("Unsupported platform");
#endif
}

void OutOfProcessSession::requestAbort() noexcept {
    aborting_.store(true, std::memory_order_release);
    auto_respawn_.store(false, std::memory_order_release);
#ifdef _WIN32
    std::scoped_lock plock(pipe_handle_mutex_);
    if (pipe_ != INVALID_HANDLE_VALUE) {
        CancelIoEx(pipe_, nullptr);
    }
#endif
}

void OutOfProcessSession::shutdownWorker(bool graceful) noexcept {
#ifdef _WIN32
    const bool aborted = aborting_.load(std::memory_order_acquire);
    HANDLE pipe_to_close = INVALID_HANDLE_VALUE;
    {
        std::scoped_lock plock(pipe_handle_mutex_);
        pipe_to_close = pipe_;
        pipe_ = INVALID_HANDLE_VALUE;
    }
    if (pipe_to_close != INVALID_HANDLE_VALUE) {
        if (graceful && !aborted && process_ != nullptr) {
            DWORD code = 0;
            if (GetExitCodeProcess(process_, &code) != 0 && code == STILL_ACTIVE) {
                (void)ipc::sendPipeMessage(pipe_to_close, ipc::MsgType::Shutdown, {});
            }
        }
        CancelIoEx(pipe_to_close, nullptr);
        DisconnectNamedPipe(pipe_to_close);
        CloseHandle(pipe_to_close);
    }
    shm_ring_.close();
    if (process_ != nullptr) {
        if (graceful && !aborted) {
            if (WaitForSingleObject(process_, 800) != WAIT_OBJECT_0) {
                TerminateProcess(process_, 1);
                WaitForSingleObject(process_, 300);
            }
        } else {
            TerminateProcess(process_, 1);
            WaitForSingleObject(process_, 300);
        }
        CloseHandle(process_);
        process_ = nullptr;
    }
    worker_pid_.store(0, std::memory_order_release);
#else
    (void)graceful;
#endif
}

avs::ScriptError OutOfProcessSession::handleTransportFailure(const std::string& operation,
                                                             const std::string& io_detail) {
#ifdef _WIN32
    if (aborting_.load(std::memory_order_acquire)) {
        shutdownWorker(/*graceful=*/false);
        return avs::ScriptError{.message = "Isolated worker aborted for shutdown"};
    }
    const std::uint32_t crashed_pid = worker_pid_.load(std::memory_order_acquire);
    DWORD exit_code = 0;
    if (process_ != nullptr) {
        WaitForSingleObject(process_, 500);
        if (!GetExitCodeProcess(process_, &exit_code) || exit_code == STILL_ACTIVE) {
            TerminateProcess(process_, 1);
            WaitForSingleObject(process_, 300);
            exit_code = 0xE0000001u;
        }
    }
    shutdownWorker(/*graceful=*/false);
    {
        std::scoped_lock lock(info_mutex_);
        cached_info_.reset();
    }
    active_revision_ = 0;

    const std::uint32_t count = crash_count_.fetch_add(1, std::memory_order_acq_rel) + 1;
    bool respawned = false;
    std::string respawn_err;
    if (auto_respawn_.load(std::memory_order_acquire)) {
        if (auto r = spawnWorkerLocked(); r.has_value()) {
            respawned = true;
        } else {
            respawn_err = r.error();
        }
    }

    const std::string desc = describeNtStatus(exit_code);
    std::string msg = std::format(
        "Isolated worker crashed during {} ({}, PID {}). Host UI is unaffected. {}", operation,
        desc, crashed_pid,
        respawned ? "A fresh worker was automatically respawned — edit your script or press F5 to reload."
                  : (respawn_err.empty() ? "Click Respawn Worker to restart isolation."
                                         : std::format("Respawn failed: {}", respawn_err)));

    if (config_.on_worker_crashed) {
        config_.on_worker_crashed(WorkerCrashEvent{
            .exit_code = exit_code,
            .worker_pid = crashed_pid,
            .crash_count = count,
            .auto_respawned = respawned,
            .detail = msg,
        });
    }
    (void)io_detail;
    return avs::ScriptError{.message = std::move(msg)};
#else
    return avs::ScriptError{.message = std::format("{}: {}", operation, io_detail)};
#endif
}

}  // namespace avsprism::engine
