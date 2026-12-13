#pragma once

#include <cstdint>
#include <functional>
#include <optional>

namespace avsprism::engine {

enum class PlaybackState : std::uint8_t {
    Stopped = 0,
    Playing,
    Paused,
};

enum class PlaybackMode : std::uint8_t {
    DropFrames = 0,      // Real-time synced to master clock (drops frames if decode lags)
    PlayEveryFrame = 1,  // Advances at most 1 frame per tick regardless of decode time
};

class PlaybackController final {
public:
    using ClockSource = std::function<double()>;

    PlaybackController();

    void configureClip(int total_frames, std::uint32_t fps_num, std::uint32_t fps_den);
    void setClockSource(ClockSource clock_fn);

    void play(int start_frame = -1);
    void pause();
    void stop();
    void setCurrentFrame(int frame);

    void setMode(PlaybackMode mode) noexcept { mode_ = mode; }
    void setLoopEnabled(bool enabled) noexcept { loop_enabled_ = enabled; }
    void setLoopRange(int start_frame, int end_frame);
    void clearLoopRange() noexcept { has_loop_range_ = false; }
    void setSpeed(double multiplier);
    void setReverse(bool reverse);

    // Evaluates the clock and returns the target frame if the frame should advance.
    [[nodiscard]] std::optional<int> tick();
    [[nodiscard]] std::optional<int> tickAt(double now_seconds);

    // Call whenever a frame is presented to update rolling measured FPS telemetry.
    void recordPresentedFrame(double now_seconds);

    [[nodiscard]] PlaybackState state() const noexcept { return state_; }
    [[nodiscard]] PlaybackMode mode() const noexcept { return mode_; }
    [[nodiscard]] int currentFrame() const noexcept { return current_frame_; }
    [[nodiscard]] int totalFrames() const noexcept { return total_frames_; }
    [[nodiscard]] double nominalFps() const noexcept;
    [[nodiscard]] double measuredFps() const noexcept { return measured_fps_; }
    [[nodiscard]] double speed() const noexcept { return speed_; }
    [[nodiscard]] bool isReverse() const noexcept { return reverse_; }
    [[nodiscard]] bool isLoopEnabled() const noexcept { return loop_enabled_; }

    [[nodiscard]] double frameToSeconds(int frame) const noexcept;
    [[nodiscard]] int secondsToFrame(double seconds) const noexcept;

private:
    [[nodiscard]] double nowSeconds() const;
    void reanchorClock(double now_seconds) noexcept;
    [[nodiscard]] int rangeStart() const noexcept;
    [[nodiscard]] int rangeEnd() const noexcept;

    ClockSource clock_;
    PlaybackState state_ = PlaybackState::Stopped;
    PlaybackMode mode_ = PlaybackMode::DropFrames;

    int total_frames_ = 0;
    std::uint32_t fps_num_ = 24;
    std::uint32_t fps_den_ = 1;

    int current_frame_ = 0;
    int anchor_frame_ = 0;
    double anchor_time_ = 0.0;
    double last_step_time_ = 0.0;

    bool loop_enabled_ = true;
    bool has_loop_range_ = false;
    int loop_start_ = 0;
    int loop_end_ = 0;

    double speed_ = 1.0;
    bool reverse_ = false;

    double fps_window_start_ = 0.0;
    int fps_window_frames_ = 0;
    double measured_fps_ = 0.0;
};

}  // namespace avsprism::engine
