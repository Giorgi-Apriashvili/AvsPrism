#pragma once

#include "engine/AudioRingBuffer.h"
#include "engine/IAudioBackend.h"

#include <atomic>
#include <mutex>
#include <thread>

namespace avsprism::engine {

// Native Windows 11 WASAPI (IAudioClient3 + event-driven shared mode + hardware IAudioClock)
// audio output backend with MMCSS "Pro Audio" scheduling and lock-free SPSC buffering.
class WasapiAudioEngine final : public IAudioBackend {
public:
    WasapiAudioEngine();
    ~WasapiAudioEngine() override;

    WasapiAudioEngine(const WasapiAudioEngine&) = delete;
    WasapiAudioEngine& operator=(const WasapiAudioEngine&) = delete;

    [[nodiscard]] std::expected<void, std::string> start(
        const AudioStreamSpec& spec, std::int64_t start_sample,
        AudioPullCallback pull_cb) override;
    void stop() override;
    void seekSamples(std::int64_t sample_position) override;

    void setVolume(float linear_gain) noexcept override;
    void setMuted(bool muted) noexcept override;
    void setLoopWindow(std::int64_t start_sample, std::int64_t end_sample,
                       std::int64_t pause_gap_samples = 0);
    void clearLoopWindow() noexcept;
    [[nodiscard]] bool isLooping() const noexcept {
        const auto ls = loop_start_sample_.load(std::memory_order_acquire);
        const auto le = loop_end_sample_.load(std::memory_order_acquire);
        return ls >= 0 && le > ls;
    }

    [[nodiscard]] float volume() const noexcept override {
        return volume_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] bool isMuted() const noexcept override {
        return muted_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] bool isRunning() const noexcept override {
        return running_.load(std::memory_order_acquire);
    }
    [[nodiscard]] double playbackClockSeconds() const noexcept override {
        return clock_seconds_.load(std::memory_order_acquire);
    }

private:
    void producerLoop(std::stop_token stop_token);
    void renderLoop(std::stop_token stop_token);

    AudioStreamSpec spec_;
    AudioPullCallback pull_cb_;
    AudioRingBuffer ring_{262144};

    int device_rate_ = 48000;
    int device_channels_ = 2;

    std::atomic<bool> running_{false};
    std::atomic<float> volume_{1.0f};
    std::atomic<bool> muted_{false};
    std::atomic<std::int64_t> producer_sample_{0};
    std::atomic<std::int64_t> seek_epoch_{0};
    std::atomic<std::int64_t> loop_start_sample_{-1};
    std::atomic<std::int64_t> loop_end_sample_{-1};
    std::atomic<std::int64_t> loop_gap_samples_{0};
    std::atomic<double> anchor_seconds_{0.0};
    std::atomic<double> clock_seconds_{-1.0};

    std::mutex lifecycle_mutex_;
    std::jthread producer_thread_;
    std::jthread render_thread_;
};

}  // namespace avsprism::engine
