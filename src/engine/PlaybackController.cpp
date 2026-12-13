#include "engine/PlaybackController.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace avsprism::engine {

namespace {

double steadySeconds() noexcept {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

}  // namespace

PlaybackController::PlaybackController() : clock_(steadySeconds) {}

void PlaybackController::configureClip(int total_frames, std::uint32_t fps_num,
                                       std::uint32_t fps_den) {
    total_frames_ = std::max(0, total_frames);
    fps_num_ = fps_num > 0 ? fps_num : 24;
    fps_den_ = fps_den > 0 ? fps_den : 1;
    current_frame_ = (total_frames_ > 0) ? std::clamp(current_frame_, 0, total_frames_ - 1) : 0;
    if (has_loop_range_) {
        setLoopRange(loop_start_, loop_end_);
    }
    if (state_ == PlaybackState::Playing) {
        reanchorClock(nowSeconds());
    }
}

void PlaybackController::setClockSource(ClockSource clock_fn) {
    clock_ = clock_fn ? std::move(clock_fn) : ClockSource(steadySeconds);
    if (state_ == PlaybackState::Playing) {
        reanchorClock(nowSeconds());
    }
}

void PlaybackController::play(int start_frame) {
    if (total_frames_ <= 0) {
        return;
    }
    if (start_frame >= 0) {
        current_frame_ = std::clamp(start_frame, 0, total_frames_ - 1);
    }
    state_ = PlaybackState::Playing;
    reanchorClock(nowSeconds());
}

void PlaybackController::pause() {
    if (state_ == PlaybackState::Playing) {
        state_ = PlaybackState::Paused;
        measured_fps_ = 0.0;
    }
}

void PlaybackController::stop() {
    state_ = PlaybackState::Stopped;
    current_frame_ = rangeStart();
    measured_fps_ = 0.0;
}

void PlaybackController::setCurrentFrame(int frame) {
    if (total_frames_ <= 0) {
        current_frame_ = 0;
        return;
    }
    current_frame_ = std::clamp(frame, 0, total_frames_ - 1);
    if (state_ == PlaybackState::Playing) {
        reanchorClock(nowSeconds());
    }
}

void PlaybackController::setLoopRange(int start_frame, int end_frame) {
    if (total_frames_ <= 0) {
        has_loop_range_ = false;
        return;
    }
    const int a = std::clamp(start_frame, 0, total_frames_ - 1);
    const int b = std::clamp(end_frame, 0, total_frames_ - 1);
    loop_start_ = std::min(a, b);
    loop_end_ = std::max(a, b);
    has_loop_range_ = true;
}

void PlaybackController::setSpeed(double multiplier) {
    speed_ = std::clamp(multiplier, 0.05, 16.0);
    if (state_ == PlaybackState::Playing) {
        reanchorClock(nowSeconds());
    }
}

void PlaybackController::setReverse(bool reverse) {
    if (reverse_ == reverse) {
        return;
    }
    reverse_ = reverse;
    if (state_ == PlaybackState::Playing) {
        reanchorClock(nowSeconds());
    }
}

std::optional<int> PlaybackController::tick() {
    return tickAt(nowSeconds());
}

std::optional<int> PlaybackController::tickAt(double now_seconds) {
    if (state_ != PlaybackState::Playing || total_frames_ <= 1) {
        return std::nullopt;
    }

    const double effective_fps = nominalFps() * speed_;
    if (effective_fps <= 0.0) {
        return std::nullopt;
    }

    const int r_start = rangeStart();
    const int r_end = rangeEnd();
    const int span = r_end - r_start + 1;
    if (span <= 1) {
        return std::nullopt;
    }

    const int dir = reverse_ ? -1 : 1;
    int next_frame = current_frame_;

    if (mode_ == PlaybackMode::PlayEveryFrame) {
        const double frame_period = 1.0 / effective_fps;
        if (now_seconds - last_step_time_ < frame_period) {
            return std::nullopt;
        }
        last_step_time_ = now_seconds;
        next_frame = current_frame_ + dir;
        if (next_frame > r_end) {
            if (loop_enabled_) {
                next_frame = r_start;
            } else {
                current_frame_ = r_end;
                state_ = PlaybackState::Paused;
                return std::nullopt;
            }
        } else if (next_frame < r_start) {
            if (loop_enabled_) {
                next_frame = r_end;
            } else {
                current_frame_ = r_start;
                state_ = PlaybackState::Paused;
                return std::nullopt;
            }
        }
    } else {
        const double elapsed = std::max(0.0, now_seconds - anchor_time_);
        const auto delta = static_cast<std::int64_t>(std::floor(elapsed * effective_fps));
        const std::int64_t raw = static_cast<std::int64_t>(anchor_frame_) + delta * dir;

        if (raw > r_end) {
            if (loop_enabled_) {
                const std::int64_t wrapped = (raw - r_start) % span;
                next_frame = r_start + static_cast<int>(wrapped);
            } else {
                next_frame = r_end;
                state_ = PlaybackState::Paused;
            }
        } else if (raw < r_start) {
            if (loop_enabled_) {
                std::int64_t wrapped = (raw - r_start) % span;
                if (wrapped < 0) {
                    wrapped += span;
                }
                next_frame = r_start + static_cast<int>(wrapped);
            } else {
                next_frame = r_start;
                state_ = PlaybackState::Paused;
            }
        } else {
            next_frame = static_cast<int>(raw);
        }
    }

    if (next_frame == current_frame_) {
        return std::nullopt;
    }
    current_frame_ = next_frame;
    return current_frame_;
}

void PlaybackController::recordPresentedFrame(double now_seconds) {
    if (fps_window_start_ <= 0.0) {
        fps_window_start_ = now_seconds;
        fps_window_frames_ = 1;
        return;
    }
    ++fps_window_frames_;
    const double dt = now_seconds - fps_window_start_;
    if (dt >= 0.25) {
        measured_fps_ = static_cast<double>(fps_window_frames_) / dt;
        fps_window_start_ = now_seconds;
        fps_window_frames_ = 0;
    }
}

double PlaybackController::nominalFps() const noexcept {
    return (fps_den_ > 0) ? (static_cast<double>(fps_num_) / static_cast<double>(fps_den_)) : 0.0;
}

double PlaybackController::frameToSeconds(int frame) const noexcept {
    const double rate = nominalFps();
    return (rate > 0.0) ? (static_cast<double>(frame) / rate) : 0.0;
}

int PlaybackController::secondsToFrame(double seconds) const noexcept {
    if (total_frames_ <= 0 || seconds <= 0.0) {
        return 0;
    }
    const int f = static_cast<int>(std::llround(seconds * nominalFps()));
    return std::clamp(f, 0, total_frames_ - 1);
}

double PlaybackController::nowSeconds() const {
    return clock_ ? clock_() : steadySeconds();
}

void PlaybackController::reanchorClock(double now_seconds) noexcept {
    anchor_frame_ = current_frame_;
    anchor_time_ = now_seconds;
    last_step_time_ = now_seconds;
}

int PlaybackController::rangeStart() const noexcept {
    return has_loop_range_ ? loop_start_ : 0;
}

int PlaybackController::rangeEnd() const noexcept {
    if (total_frames_ <= 0) {
        return 0;
    }
    return has_loop_range_ ? loop_end_ : (total_frames_ - 1);
}

}  // namespace avsprism::engine
