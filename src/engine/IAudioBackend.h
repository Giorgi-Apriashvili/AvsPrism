#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <string>

namespace avsprism::engine {

struct AudioStreamSpec {
    int sample_rate = 48000;
    int channels = 2;
    int avs_sample_type = 0;  // AVS_SAMPLE_INT8/16/24/32/FLOAT
    std::int64_t total_samples = 0;
};

// Pulls raw interleaved AviSynth+ audio samples into `dst_bytes`.
// Returns true on success, false on EOF or error.
using AudioPullCallback =
    std::function<bool(void* dst_bytes, std::int64_t start_sample, std::int64_t sample_count)>;

class IAudioBackend {
public:
    virtual ~IAudioBackend() = default;

    [[nodiscard]] virtual std::expected<void, std::string> start(
        const AudioStreamSpec& spec, std::int64_t start_sample, AudioPullCallback pull_cb) = 0;
    virtual void stop() = 0;
    virtual void seekSamples(std::int64_t sample_position) = 0;

    virtual void setVolume(float linear_gain) noexcept = 0;
    virtual void setMuted(bool muted) noexcept = 0;

    [[nodiscard]] virtual float volume() const noexcept = 0;
    [[nodiscard]] virtual bool isMuted() const noexcept = 0;
    [[nodiscard]] virtual bool isRunning() const noexcept = 0;

    // Hardware audio clock position in seconds (from start of clip), or negative if inactive.
    [[nodiscard]] virtual double playbackClockSeconds() const noexcept = 0;
};

}  // namespace avsprism::engine
