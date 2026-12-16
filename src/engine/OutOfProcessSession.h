#pragma once

#include "engine/ISessionBackend.h"
#include "engine/WorkerIpc.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace avsprism::engine {

struct WorkerCrashEvent {
    std::uint32_t exit_code = 0;
    std::uint32_t worker_pid = 0;
    std::uint32_t crash_count = 0;
    bool auto_respawned = false;
    std::string detail;
};

struct OutOfProcessSessionConfig {
    std::filesystem::path worker_exe_path;  // empty = auto-locate AvsPrismWorker.exe
    std::filesystem::path avs_dll_path;     // empty = auto-detect AviSynth.dll
    bool auto_respawn = true;
    std::function<void(const WorkerCrashEvent&)> on_worker_crashed;
};

// Out-of-process ISessionBackend backed by AvsPrismWorker.exe over a Win32 Named Pipe
// and a CreateFileMappingW shared-memory frame/audio ring, protected by a Win32 Job Object.
class OutOfProcessSession final : public ISessionBackend {
public:
    explicit OutOfProcessSession(OutOfProcessSessionConfig config = {});
    ~OutOfProcessSession() override;

    OutOfProcessSession(const OutOfProcessSession&) = delete;
    OutOfProcessSession& operator=(const OutOfProcessSession&) = delete;

    void setAutoloadDirs(std::vector<std::filesystem::path> dirs) override;
    void setMemoryMaxMb(int megabytes) override;

    [[nodiscard]] std::expected<CompileOutcome, avs::ScriptError> compileScript(
        std::string_view script_utf8, const std::filesystem::path& script_path,
        std::uint64_t revision) override;

    [[nodiscard]] std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> decodeFrame(
        int frame_number, std::uint64_t revision) override;

    [[nodiscard]] std::expected<void, avs::ScriptError> readAudio(
        void* buffer, std::int64_t start_sample, std::int64_t sample_count) override;

    [[nodiscard]] std::expected<std::string, avs::ScriptError> dumpFilterGraph(
        int mode = 0) override;

    [[nodiscard]] std::optional<avs::ClipInfo> clipInfo() const override;
    void reset() override;
    void requestAbort() noexcept override;

    // Lifecycle & crash recovery helpers
    [[nodiscard]] std::expected<void, std::string> respawnWorker();
    void setAutoRespawn(bool enabled) noexcept { auto_respawn_.store(enabled, std::memory_order_release); }
    [[nodiscard]] bool autoRespawn() const noexcept { return auto_respawn_.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint32_t workerPid() const noexcept { return worker_pid_.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint32_t crashCount() const noexcept { return crash_count_.load(std::memory_order_acquire); }
    [[nodiscard]] bool isWorkerAlive() const noexcept;

    [[nodiscard]] static std::filesystem::path defaultWorkerExecutablePath();

private:
    [[nodiscard]] std::expected<void, std::string> ensureWorkerStarted();
    [[nodiscard]] std::expected<void, std::string> spawnWorkerLocked();
    [[nodiscard]] std::expected<void, std::string> pushConfigToWorker();
    void shutdownWorker(bool graceful) noexcept;
    avs::ScriptError handleTransportFailure(const std::string& operation,
                                            const std::string& io_detail);

    OutOfProcessSessionConfig config_;
    std::atomic<bool> auto_respawn_{true};
    std::atomic<bool> aborting_{false};
    std::atomic<std::uint32_t> worker_pid_{0};
    std::atomic<std::uint32_t> crash_count_{0};

    std::vector<std::filesystem::path> autoload_dirs_;
    int memory_max_mb_ = 0;
    bool config_dirty_ = true;
    std::uint64_t active_revision_ = 0;

    mutable std::mutex info_mutex_;
    mutable std::mutex pipe_handle_mutex_;
    std::optional<avs::ClipInfo> cached_info_;

#ifdef _WIN32
    HANDLE job_ = nullptr;
    HANDLE process_ = nullptr;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    std::wstring shm_prefix_;
    ipc::SharedMemoryRing shm_ring_;
#endif
};

}  // namespace avsprism::engine
