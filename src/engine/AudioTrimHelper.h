#pragma once

#include "engine/CropAnalyzer.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

enum class AudioLoopMode : std::uint8_t {
    FromCurrentFrame = 0,    // [frame .. frame + duration] — ideal for Start / In point
    ToCurrentFrame = 1,      // [frame - duration .. frame] — ideal for End / Out point
    AroundCurrentFrame = 2,  // [frame - duration/2 .. frame + duration/2]
};

enum class AudioTrimFormat : std::uint8_t {
    VideoTrim = 0,         // Trim(start, end)
    VideoTrimPadFalse = 1, // Trim(start, end, pad=false)
    AudioTrimSeconds = 2,  // AudioTrim(start_sec, end_sec)
};

struct AudioLoopWindow {
    int anchor_frame = 0;
    int start_frame = 0;
    int end_frame = 0;  // inclusive frame bound
    std::int64_t anchor_sample = 0;
    std::int64_t start_sample = 0;
    std::int64_t end_sample = 0;  // exclusive sample bound
    double anchor_seconds = 0.0;
    double start_seconds = 0.0;
    double end_seconds = 0.0;

    [[nodiscard]] bool isValid() const noexcept { return end_sample > start_sample; }
    [[nodiscard]] std::int64_t sampleCount() const noexcept {
        return isValid() ? (end_sample - start_sample) : 0;
    }
};

struct WaveformPeak {
    float min_val = 0.0f;
    float max_val = 0.0f;
    float rms = 0.0f;
};

struct TrimScriptEdit {
    std::string updated_script;
    std::string trim_statement;
    std::size_t new_cursor_offset = 0;
    bool script_modified = false;
};

// Computes sample-exact and frame-exact loop bounds for auditioning audio around `current_frame`.
[[nodiscard]] AudioLoopWindow computeAudioLoopWindow(int current_frame, int total_frames,
                                                     double fps, int sample_rate,
                                                     std::int64_t total_samples,
                                                     AudioLoopMode mode,
                                                     double duration_seconds) noexcept;

// Computes downmixed min/max/RMS waveform buckets from any AviSynth+ PCM buffer (8/16/24/32i/32f).
[[nodiscard]] std::vector<WaveformPeak> computeWaveformEnvelope(const void* raw_pcm,
                                                                int sample_frames, int channels,
                                                                int avs_sample_type,
                                                                int bucket_count);

// Formats Trim(start, end), Trim(start, end, pad=false), or AudioTrim(start_sec, end_sec).
[[nodiscard]] std::string formatAudioTrimCommand(int start_frame, int end_frame, double fps,
                                                 AudioTrimFormat format);

// Formats duration in mm:ss.mmm (or hh:mm:ss.mmm) for readout display.
[[nodiscard]] std::string formatDurationTimecode(double seconds);

// Inserts a formatted Trim() / AudioTrim() statement into an AviSynth script.
[[nodiscard]] TrimScriptEdit applyTrimCommandToScript(std::string_view script,
                                                      std::size_t cursor_byte_offset,
                                                      std::string_view trim_statement,
                                                      CropInsertMode mode);

}  // namespace avsprism::engine
