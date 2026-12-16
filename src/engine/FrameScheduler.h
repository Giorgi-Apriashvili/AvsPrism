#pragma once

#include "engine/FrameCache.h"
#include "engine/ISessionBackend.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace avsprism::engine {

struct FrameDelivery {
    std::uint64_t revision = 0;
    std::uint64_t generation = 0;
    int frame_number = 0;
    std::shared_ptr<const avs::FrameBuffer> frame;
    bool from_cache = false;
    double decode_ms = 0.0;
};

struct FrameSchedulerConfig {
    int prefetch_ahead = 8;
    int prefetch_behind = 2;
    bool auto_decode_on_compile = true;
};

struct SessionTelemetry {
    std::uint64_t active_revision = 0;
    double last_compile_ms = 0.0;
    double last_decode_ms = 0.0;
    double avg_decode_ms = 0.0;
    std::uint64_t coalesced_seeks = 0;
    std::uint64_t decoded_frames = 0;
    std::uint64_t prefetched_frames = 0;
    FrameCacheStats cache_stats;
};

enum class SchedulerActivity : std::uint8_t {
    Idle = 0,
    Compiling,
    Decoding,
};

struct SchedulerActivityEvent {
    SchedulerActivity kind = SchedulerActivity::Idle;
    std::uint64_t revision = 0;
    int frame_number = -1;
};

struct FrameSchedulerCallbacks {
    std::function<void(std::uint64_t, std::expected<CompileOutcome, avs::ScriptError>)> on_compiled;
    std::function<void(FrameDelivery)> on_frame_ready;
    std::function<void(std::uint64_t, std::uint64_t, int, avs::ScriptError)> on_frame_error;
    std::function<void(std::uint64_t)> on_cache_updated;
    std::function<void(SchedulerActivityEvent)> on_activity;
};

class FrameScheduler final {
public:
    FrameScheduler(std::unique_ptr<ISessionBackend> backend, std::shared_ptr<FrameCache> cache,
                   FrameSchedulerConfig config = {});
    ~FrameScheduler();

    FrameScheduler(const FrameScheduler&) = delete;
    FrameScheduler& operator=(const FrameScheduler&) = delete;
    FrameScheduler(FrameScheduler&&) = delete;
    FrameScheduler& operator=(FrameScheduler&&) = delete;

    void setCallbacks(FrameSchedulerCallbacks callbacks);
    void setConfig(FrameSchedulerConfig config);

    // Schedules asynchronous script compilation on the dedicated worker thread.
    // Returns the newly assigned monotonic revision token.
    std::uint64_t compileScript(std::string script_utf8, std::filesystem::path script_path = {},
                                int initial_frame = -1);

    // Requests frame display. Instantaneous if present in FrameCache; otherwise
    // coalesces with any unstarted pending seek (latest-wins).
    // Returns the monotonic seek generation token.
    std::uint64_t seek(int frame_number);

    // Thread-safe audio read serialized against the underlying clip.
    [[nodiscard]] std::expected<void, avs::ScriptError> readAudio(void* buffer,
                                                                  std::int64_t start_sample,
                                                                  std::int64_t sample_count);

    [[nodiscard]] std::expected<std::string, avs::ScriptError> dumpFilterGraph(int mode = 0);

    // Thread-safe synchronous frame fetch for background analysis (e.g. multi-frame Auto-crop).
    // Returns cached frame if available; otherwise decodes under backend_mutex_ and populates cache.
    [[nodiscard]] std::expected<std::shared_ptr<const avs::FrameBuffer>, avs::ScriptError>
    fetchFrameForAnalysis(int frame_number, std::uint64_t expected_revision);

    void setAutoloadDirs(std::vector<std::filesystem::path> dirs);
    void setMemoryMaxMb(int megabytes);
    void clearCache();

    void requestStop() noexcept;
    [[nodiscard]] bool waitForStop(std::chrono::milliseconds timeout);
    void shutdown();

    [[nodiscard]] std::uint64_t activeRevision() const noexcept {
        return active_revision_.load(std::memory_order_acquire);
    }
    [[nodiscard]] std::optional<avs::ClipInfo> clipInfo() const;
    [[nodiscard]] std::vector<FrameRange> cachedRanges() const;
    [[nodiscard]] SessionTelemetry telemetry() const;

private:
    struct PendingCompile {
        std::uint64_t revision = 0;
        std::string script_utf8;
        std::filesystem::path script_path;
        int initial_frame = -1;
    };

    struct PendingSeek {
        std::uint64_t revision = 0;
        std::uint64_t generation = 0;
        int frame_number = 0;
    };

    void workerLoop(std::stop_token stop_token);
    void notifyActivity(SchedulerActivity kind, std::uint64_t revision, int frame = -1);
    void rebuildPrefetchLocked(int anchor_frame, int direction);
    void recordDecodeTimingLocked(double ms);

    std::unique_ptr<ISessionBackend> backend_;
    std::shared_ptr<FrameCache> cache_;

    mutable std::mutex mutex_;
    std::mutex backend_mutex_;
    std::condition_variable cv_;
    std::condition_variable stopped_cv_;

    FrameSchedulerConfig config_;
    FrameSchedulerCallbacks callbacks_;

    std::atomic<std::uint64_t> active_revision_{0};
    std::uint64_t next_revision_ = 1;
    std::uint64_t next_generation_ = 1;
    int total_frames_ = 0;
    int last_seek_frame_ = 0;
    int last_direction_ = 1;

    std::optional<PendingCompile> pending_compile_;
    std::optional<PendingSeek> pending_seek_;
    std::optional<std::vector<std::filesystem::path>> pending_autoload_dirs_;
    std::deque<int> prefetch_queue_;

    double last_compile_ms_ = 0.0;
    double last_decode_ms_ = 0.0;
    double ema_decode_ms_ = 0.0;
    std::uint64_t coalesced_seeks_ = 0;
    std::uint64_t decoded_frames_ = 0;
    std::uint64_t prefetched_frames_ = 0;
    bool stopping_ = false;
    bool worker_exited_ = false;

    std::jthread worker_;
};

}  // namespace avsprism::engine
