#include "engine/FrameScheduler.h"

#include <algorithm>
#include <chrono>

#ifdef _WIN32
#include <objbase.h>
#endif

namespace avsprism::engine {

namespace {

struct ScopedComInit {
#ifdef _WIN32
    bool initialized = false;
    ScopedComInit() noexcept {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        initialized = SUCCEEDED(hr);
    }
    ~ScopedComInit() noexcept {
        if (initialized) {
            CoUninitialize();
        }
    }
#endif
};

}  // namespace

FrameScheduler::FrameScheduler(std::unique_ptr<ISessionBackend> backend,
                               std::shared_ptr<FrameCache> cache, FrameSchedulerConfig config)
    : backend_(std::move(backend)),
      cache_(cache ? std::move(cache) : std::make_shared<FrameCache>()),
      config_(config),
      worker_([this](std::stop_token st) { workerLoop(std::move(st)); }) {}

FrameScheduler::~FrameScheduler() {
    shutdown();
}

void FrameScheduler::setCallbacks(FrameSchedulerCallbacks callbacks) {
    std::scoped_lock lock(mutex_);
    callbacks_ = std::move(callbacks);
}

void FrameScheduler::setConfig(FrameSchedulerConfig config) {
    std::scoped_lock lock(mutex_);
    config_ = config;
}

std::uint64_t FrameScheduler::compileScript(std::string script_utf8,
                                            std::filesystem::path script_path, int initial_frame) {
    std::uint64_t rev = 0;
    {
        std::scoped_lock lock(mutex_);
        rev = next_revision_++;
        active_revision_.store(rev, std::memory_order_release);
        pending_compile_ = PendingCompile{
            .revision = rev,
            .script_utf8 = std::move(script_utf8),
            .script_path = std::move(script_path),
            .initial_frame = initial_frame,
        };
        pending_seek_.reset();
        prefetch_queue_.clear();
    }
    cv_.notify_one();
    return rev;
}

std::uint64_t FrameScheduler::seek(int frame_number) {
    std::shared_ptr<const avs::FrameBuffer> cached;
    std::function<void(FrameDelivery)> on_ready;
    std::uint64_t rev = 0;
    std::uint64_t gen = 0;
    int clamped = 0;

    {
        std::scoped_lock lock(mutex_);
        rev = active_revision_.load(std::memory_order_acquire);
        gen = next_generation_++;
        clamped = (total_frames_ > 0) ? std::clamp(frame_number, 0, total_frames_ - 1)
                                      : std::max(0, frame_number);

        const int delta = clamped - last_seek_frame_;
        if (delta != 0) {
            last_direction_ = (delta > 0) ? 1 : -1;
        }
        last_seek_frame_ = clamped;

        // Instant zero-latency cache hit path when no compile is pending.
        if (!pending_compile_.has_value() && rev > 0) {
            cached = cache_->get(rev, clamped);
        }

        if (cached) {
            if (pending_seek_.has_value()) {
                ++coalesced_seeks_;
                pending_seek_.reset();
            }
            rebuildPrefetchLocked(clamped, last_direction_);
            on_ready = callbacks_.on_frame_ready;
        } else {
            if (pending_seek_.has_value()) {
                ++coalesced_seeks_;
            }
            pending_seek_ = PendingSeek{
                .revision = rev,
                .generation = gen,
                .frame_number = clamped,
            };
            rebuildPrefetchLocked(clamped, last_direction_);
        }
    }

    cv_.notify_one();

    if (cached && on_ready) {
        on_ready(FrameDelivery{
            .revision = rev,
            .generation = gen,
            .frame_number = clamped,
            .frame = std::move(cached),
            .from_cache = true,
            .decode_ms = 0.0,
        });
    }
    return gen;
}

std::expected<void, avs::ScriptError> FrameScheduler::readAudio(void* buffer,
                                                                std::int64_t start_sample,
                                                                std::int64_t sample_count) {
    std::scoped_lock lock(backend_mutex_);
    if (!backend_) {
        return std::unexpected(avs::ScriptError{.message = "Session backend unavailable"});
    }
    return backend_->readAudio(buffer, start_sample, sample_count);
}

std::expected<std::string, avs::ScriptError> FrameScheduler::dumpFilterGraph(int mode) {
    std::scoped_lock lock(backend_mutex_);
    if (!backend_) {
        return std::unexpected(avs::ScriptError{.message = "Session backend unavailable"});
    }
    return backend_->dumpFilterGraph(mode);
}

std::expected<std::shared_ptr<const avs::FrameBuffer>, avs::ScriptError>
FrameScheduler::fetchFrameForAnalysis(int frame_number, std::uint64_t expected_revision) {
    if (expected_revision == 0 ||
        active_revision_.load(std::memory_order_acquire) != expected_revision) {
        return std::unexpected(avs::ScriptError{.message = "Stale script revision"});
    }
    int clamped = std::max(0, frame_number);
    {
        std::scoped_lock lock(mutex_);
        if (stopping_) {
            return std::unexpected(avs::ScriptError{.message = "Scheduler shutting down"});
        }
        if (total_frames_ > 0) {
            clamped = std::clamp(frame_number, 0, total_frames_ - 1);
        }
    }
    if (auto hit = cache_->get(expected_revision, clamped)) {
        return hit;
    }

    std::scoped_lock bio(backend_mutex_);
    if (active_revision_.load(std::memory_order_acquire) != expected_revision) {
        return std::unexpected(avs::ScriptError{.message = "Stale script revision"});
    }
    if (!backend_) {
        return std::unexpected(avs::ScriptError{.message = "Session backend unavailable"});
    }
    auto decoded = backend_->decodeFrame(clamped, expected_revision);
    if (!decoded.has_value()) {
        return std::unexpected(std::move(decoded.error()));
    }
    if (!*decoded) {
        return std::unexpected(avs::ScriptError{.message = "Null frame decoded"});
    }
    if (active_revision_.load(std::memory_order_acquire) == expected_revision) {
        cache_->put(*decoded);
    }
    return std::shared_ptr<const avs::FrameBuffer>(std::move(*decoded));
}

void FrameScheduler::setAutoloadDirs(std::vector<std::filesystem::path> dirs) {
    // Store under fast metadata lock so UI never stalls waiting on an active compile/indexing job.
    std::scoped_lock lock(mutex_);
    pending_autoload_dirs_ = std::move(dirs);
}

void FrameScheduler::setMemoryMaxMb(int megabytes) {
    std::scoped_lock lock(backend_mutex_);
    if (backend_) {
        backend_->setMemoryMaxMb(megabytes);
    }
}

void FrameScheduler::clearCache() {
    cache_->clear();
    std::function<void(std::uint64_t)> on_cache;
    {
        std::scoped_lock lock(mutex_);
        prefetch_queue_.clear();
        on_cache = callbacks_.on_cache_updated;
    }
    if (on_cache) {
        on_cache(active_revision_.load(std::memory_order_acquire));
    }
}

void FrameScheduler::notifyActivity(SchedulerActivity kind, std::uint64_t revision, int frame) {
    std::function<void(SchedulerActivityEvent)> cb;
    {
        std::scoped_lock lock(mutex_);
        cb = callbacks_.on_activity;
    }
    if (cb) {
        cb(SchedulerActivityEvent{.kind = kind, .revision = revision, .frame_number = frame});
    }
}

void FrameScheduler::requestStop() noexcept {
    {
        std::scoped_lock lock(mutex_);
        if (!stopping_) {
            stopping_ = true;
            pending_compile_.reset();
            pending_seek_.reset();
            prefetch_queue_.clear();
            callbacks_ = {};
        }
    }
    if (backend_) {
        backend_->requestAbort();
    }
    worker_.request_stop();
    cv_.notify_all();
}

bool FrameScheduler::waitForStop(std::chrono::milliseconds timeout) {
    requestStop();
    {
        std::unique_lock lock(mutex_);
        if (!stopped_cv_.wait_for(lock, timeout, [this]() { return worker_exited_; })) {
            return false;
        }
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    cache_->clear();
    return true;
}

void FrameScheduler::shutdown() {
    requestStop();
    if (worker_.joinable()) {
        worker_.join();
    }
    std::scoped_lock bio(backend_mutex_);
    if (backend_) {
        backend_->reset();
    }
}

std::optional<avs::ClipInfo> FrameScheduler::clipInfo() const {
    return backend_ ? backend_->clipInfo() : std::nullopt;
}

std::vector<FrameRange> FrameScheduler::cachedRanges() const {
    return cache_->cachedRanges(active_revision_.load(std::memory_order_acquire));
}

SessionTelemetry FrameScheduler::telemetry() const {
    std::scoped_lock lock(mutex_);
    return SessionTelemetry{
        .active_revision = active_revision_.load(std::memory_order_acquire),
        .last_compile_ms = last_compile_ms_,
        .last_decode_ms = last_decode_ms_,
        .avg_decode_ms = ema_decode_ms_,
        .coalesced_seeks = coalesced_seeks_,
        .decoded_frames = decoded_frames_,
        .prefetched_frames = prefetched_frames_,
        .cache_stats = cache_->stats(),
    };
}

void FrameScheduler::rebuildPrefetchLocked(int anchor_frame, int direction) {
    prefetch_queue_.clear();
    if (total_frames_ <= 1) {
        return;
    }

    const int dir = (direction >= 0) ? 1 : -1;
    const int ahead = std::max(0, config_.prefetch_ahead);
    const int behind = std::max(0, config_.prefetch_behind);

    for (int step = 1; step <= ahead; ++step) {
        const int f = anchor_frame + dir * step;
        if (f >= 0 && f < total_frames_) {
            prefetch_queue_.push_back(f);
        }
    }
    for (int step = 1; step <= behind; ++step) {
        const int f = anchor_frame - dir * step;
        if (f >= 0 && f < total_frames_) {
            prefetch_queue_.push_back(f);
        }
    }
}

void FrameScheduler::recordDecodeTimingLocked(double ms) {
    last_decode_ms_ = ms;
    if (ema_decode_ms_ <= 0.0) {
        ema_decode_ms_ = ms;
    } else {
        ema_decode_ms_ = 0.8 * ema_decode_ms_ + 0.2 * ms;
    }
}

void FrameScheduler::workerLoop(std::stop_token stop_token) {
    ScopedComInit com_guard;

    while (true) {
        std::optional<PendingCompile> compile_job;
        std::optional<PendingSeek> seek_job;
        std::optional<int> prefetch_frame;
        std::uint64_t prefetch_rev = 0;

        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this, &stop_token]() {
                return stopping_ || stop_token.stop_requested() || pending_compile_.has_value() ||
                       pending_seek_.has_value() || !prefetch_queue_.empty();
            });
            if (stopping_ || stop_token.stop_requested()) {
                break;
            }

            if (pending_compile_.has_value()) {
                compile_job = std::move(pending_compile_);
                pending_compile_.reset();
            } else if (pending_seek_.has_value()) {
                seek_job = std::move(pending_seek_);
                pending_seek_.reset();
            } else if (!prefetch_queue_.empty()) {
                prefetch_frame = prefetch_queue_.front();
                prefetch_queue_.pop_front();
                prefetch_rev = active_revision_.load(std::memory_order_acquire);
            }
        }

        // Priority 0: Script compilation
        if (compile_job.has_value()) {
            notifyActivity(SchedulerActivity::Compiling, compile_job->revision, -1);
            cache_->purgeExceptRevision(compile_job->revision);
            std::optional<std::vector<std::filesystem::path>> dirs_to_apply;
            {
                std::scoped_lock lock(mutex_);
                if (pending_autoload_dirs_.has_value()) {
                    dirs_to_apply = std::move(pending_autoload_dirs_);
                    pending_autoload_dirs_.reset();
                }
            }
            std::expected<CompileOutcome, avs::ScriptError> outcome;
            {
                std::scoped_lock bio(backend_mutex_);
                if (dirs_to_apply.has_value()) {
                    backend_->setAutoloadDirs(std::move(*dirs_to_apply));
                }
                outcome = backend_->compileScript(compile_job->script_utf8,
                                                  compile_job->script_path, compile_job->revision);
            }

            std::function<void(std::uint64_t, std::expected<CompileOutcome, avs::ScriptError>)>
                on_compiled;
            bool should_auto_seek = false;
            int auto_frame = 0;

            {
                std::scoped_lock lock(mutex_);
                const bool still_current =
                    !stopping_ && !stop_token.stop_requested() &&
                    (compile_job->revision == active_revision_.load(std::memory_order_acquire));
                if (still_current) {
                    if (outcome.has_value()) {
                        last_compile_ms_ = outcome->compile_ms;
                        total_frames_ =
                            outcome->clip_info.has_value() ? outcome->clip_info->num_frames : 0;
                        if (total_frames_ > 0) {
                            if (pending_seek_.has_value() &&
                                pending_seek_->revision == compile_job->revision) {
                                pending_seek_->frame_number =
                                    std::clamp(pending_seek_->frame_number, 0, total_frames_ - 1);
                                rebuildPrefetchLocked(pending_seek_->frame_number, last_direction_);
                            } else if (config_.auto_decode_on_compile) {
                                const int target = (compile_job->initial_frame >= 0)
                                                       ? compile_job->initial_frame
                                                       : last_seek_frame_;
                                auto_frame = std::clamp(target, 0, total_frames_ - 1);
                                should_auto_seek = true;
                            }
                        }
                    } else {
                        total_frames_ = 0;
                    }
                    on_compiled = callbacks_.on_compiled;
                }
            }

            if (on_compiled) {
                on_compiled(compile_job->revision, outcome);
            }
            if (should_auto_seek) {
                (void)seek(auto_frame);
            } else {
                notifyActivity(SchedulerActivity::Idle, compile_job->revision, -1);
            }
            continue;
        }

        // Priority 1: Urgent coalesced seek
        if (seek_job.has_value()) {
            if (stop_token.stop_requested()) {
                break;
            }
            if (seek_job->revision != active_revision_.load(std::memory_order_acquire)) {
                notifyActivity(SchedulerActivity::Idle, seek_job->revision, -1);
                continue;
            }

            if (auto hit = cache_->get(seek_job->revision, seek_job->frame_number)) {
                std::function<void(FrameDelivery)> on_ready;
                {
                    std::scoped_lock lock(mutex_);
                    on_ready = callbacks_.on_frame_ready;
                }
                if (on_ready) {
                    on_ready(FrameDelivery{
                        .revision = seek_job->revision,
                        .generation = seek_job->generation,
                        .frame_number = seek_job->frame_number,
                        .frame = std::move(hit),
                        .from_cache = true,
                        .decode_ms = 0.0,
                    });
                }
                notifyActivity(SchedulerActivity::Idle, seek_job->revision, -1);
                continue;
            }

            notifyActivity(SchedulerActivity::Decoding, seek_job->revision, seek_job->frame_number);
            const auto t0 = std::chrono::steady_clock::now();
            std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> decoded;
            {
                std::scoped_lock bio(backend_mutex_);
                decoded = backend_->decodeFrame(seek_job->frame_number, seek_job->revision);
            }
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                    .count();

            if (stop_token.stop_requested()) {
                break;
            }
            if (seek_job->revision != active_revision_.load(std::memory_order_acquire)) {
                notifyActivity(SchedulerActivity::Idle, seek_job->revision, -1);
                continue;
            }

            if (decoded.has_value() && *decoded) {
                cache_->put(*decoded);
                std::function<void(FrameDelivery)> on_ready;
                std::function<void(std::uint64_t)> on_cache;
                {
                    std::scoped_lock lock(mutex_);
                    ++decoded_frames_;
                    recordDecodeTimingLocked(ms);
                    on_ready = callbacks_.on_frame_ready;
                    on_cache = callbacks_.on_cache_updated;
                }
                if (on_ready) {
                    on_ready(FrameDelivery{
                        .revision = seek_job->revision,
                        .generation = seek_job->generation,
                        .frame_number = seek_job->frame_number,
                        .frame = std::move(*decoded),
                        .from_cache = false,
                        .decode_ms = ms,
                    });
                }
                if (on_cache) {
                    on_cache(seek_job->revision);
                }
            } else {
                std::function<void(std::uint64_t, std::uint64_t, int, avs::ScriptError)> on_err;
                {
                    std::scoped_lock lock(mutex_);
                    on_err = callbacks_.on_frame_error;
                }
                if (on_err) {
                    on_err(seek_job->revision, seek_job->generation, seek_job->frame_number,
                           decoded.has_value()
                               ? avs::ScriptError{.message = "Null frame decoded"}
                               : std::move(decoded.error()));
                }
            }
            notifyActivity(SchedulerActivity::Idle, seek_job->revision, -1);
            continue;
        }

        // Priority 2: Low-priority directional prefetch
        if (prefetch_frame.has_value()) {
            if (prefetch_rev == 0 ||
                prefetch_rev != active_revision_.load(std::memory_order_acquire) ||
                cache_->contains(prefetch_rev, *prefetch_frame)) {
                continue;
            }

            const auto t0 = std::chrono::steady_clock::now();
            std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> decoded;
            {
                std::scoped_lock bio(backend_mutex_);
                decoded = backend_->decodeFrame(*prefetch_frame, prefetch_rev);
            }
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                    .count();

            if (stop_token.stop_requested()) {
                break;
            }
            if (prefetch_rev != active_revision_.load(std::memory_order_acquire)) {
                continue;
            }
            if (decoded.has_value() && *decoded) {
                cache_->put(*decoded);
                std::function<void(std::uint64_t)> on_cache;
                {
                    std::scoped_lock lock(mutex_);
                    ++prefetched_frames_;
                    recordDecodeTimingLocked(ms);
                    on_cache = callbacks_.on_cache_updated;
                }
                if (on_cache) {
                    on_cache(prefetch_rev);
                }
            }
        }
    }

    // Tear down active AviSynth clip & environment on the creating STA thread before
    // ScopedComInit calls CoUninitialize(), preventing cross-thread COM/DirectShow deadlocks.
    {
        std::scoped_lock bio(backend_mutex_);
        if (backend_) {
            backend_->reset();
        }
    }
    {
        std::scoped_lock lock(mutex_);
        worker_exited_ = true;
    }
    stopped_cv_.notify_all();
}

}  // namespace avsprism::engine
