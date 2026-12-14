#include "engine/AudioTrimHelper.h"
#include "engine/AudioRingBuffer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace avsprism::engine {

AudioLoopWindow computeAudioLoopWindow(int current_frame, int total_frames, double fps,
                                       int sample_rate, std::int64_t total_samples,
                                       AudioLoopMode mode, double duration_seconds) noexcept {
    AudioLoopWindow w;
    if (fps <= 0.0 || sample_rate <= 0) {
        return w;
    }

    const int max_frame = std::max(0, total_frames - 1);
    const int anchor = (total_frames > 0) ? std::clamp(current_frame, 0, max_frame)
                                          : std::max(0, current_frame);
    const double dur = std::clamp(duration_seconds, 0.1, 30.0);
    const double clip_sec =
        (total_samples > 0)
            ? (static_cast<double>(total_samples) / static_cast<double>(sample_rate))
            : (static_cast<double>(std::max(1, total_frames)) / fps);

    double anchor_sec = static_cast<double>(anchor) / fps;
    double start_sec = 0.0;
    double end_sec = 0.0;

    switch (mode) {
        case AudioLoopMode::FromCurrentFrame:
            start_sec = anchor_sec;
            end_sec = start_sec + dur;
            break;
        case AudioLoopMode::ToCurrentFrame:
            // Include the audio belonging to the anchor frame itself so the cut is after anchor_frame.
            anchor_sec = static_cast<double>(anchor + 1) / fps;
            end_sec = anchor_sec;
            start_sec = end_sec - dur;
            break;
        case AudioLoopMode::AroundCurrentFrame:
            start_sec = anchor_sec - (dur * 0.5);
            end_sec = anchor_sec + (dur * 0.5);
            break;
    }

    start_sec = std::clamp(start_sec, 0.0, clip_sec);
    end_sec = std::clamp(end_sec, start_sec, clip_sec);
    anchor_sec = std::clamp(anchor_sec, 0.0, clip_sec);

    std::int64_t s_samp = static_cast<std::int64_t>(std::llround(start_sec * sample_rate));
    std::int64_t e_samp = static_cast<std::int64_t>(std::llround(end_sec * sample_rate));
    std::int64_t a_samp = static_cast<std::int64_t>(std::llround(anchor_sec * sample_rate));
    if (total_samples > 0) {
        s_samp = std::clamp<std::int64_t>(s_samp, 0, total_samples);
        e_samp = std::clamp<std::int64_t>(e_samp, s_samp, total_samples);
        a_samp = std::clamp<std::int64_t>(a_samp, 0, total_samples);
    }

    w.anchor_frame = anchor;
    w.start_sample = s_samp;
    w.end_sample = e_samp;
    w.anchor_sample = a_samp;
    w.start_seconds = static_cast<double>(s_samp) / static_cast<double>(sample_rate);
    w.end_seconds = static_cast<double>(e_samp) / static_cast<double>(sample_rate);
    w.anchor_seconds = static_cast<double>(a_samp) / static_cast<double>(sample_rate);
    w.start_frame = std::clamp(static_cast<int>(std::floor(w.start_seconds * fps + 1e-6)), 0,
                               max_frame);
    w.end_frame = std::clamp(
        std::max(w.start_frame, static_cast<int>(std::ceil(w.end_seconds * fps - 1e-6)) - 1), 0,
        max_frame);
    return w;
}

std::vector<WaveformPeak> computeWaveformEnvelope(const void* raw_pcm, int sample_frames,
                                                  int channels, int avs_sample_type,
                                                  int bucket_count) {
    std::vector<WaveformPeak> peaks;
    if (raw_pcm == nullptr || sample_frames <= 0 || channels <= 0 || bucket_count <= 0) {
        return peaks;
    }

    std::vector<float> mono;
    convertAvsAudioToFloat32(static_cast<const std::uint8_t*>(raw_pcm), sample_frames, channels,
                             avs_sample_type, 48000, /*dst_channels=*/1, 48000, mono);
    if (mono.empty()) {
        return peaks;
    }

    const int n_buckets = std::clamp(bucket_count, 1, 2048);
    peaks.resize(static_cast<std::size_t>(n_buckets));
    const std::size_t total = mono.size();

    for (int b = 0; b < n_buckets; ++b) {
        const std::size_t s0 = (static_cast<std::size_t>(b) * total) / static_cast<std::size_t>(n_buckets);
        const std::size_t s1 = std::max(
            s0 + 1,
            (static_cast<std::size_t>(b + 1) * total) / static_cast<std::size_t>(n_buckets));
        const std::size_t clamped_s1 = std::min(s1, total);
        if (s0 >= clamped_s1) {
            continue;
        }
        float mn = mono[s0];
        float mx = mono[s0];
        double sq = 0.0;
        for (std::size_t i = s0; i < clamped_s1; ++i) {
            const float v = std::clamp(mono[i], -1.0f, 1.0f);
            mn = std::min(mn, v);
            mx = std::max(mx, v);
            sq += static_cast<double>(v) * static_cast<double>(v);
        }
        peaks[static_cast<std::size_t>(b)] = WaveformPeak{
            .min_val = mn,
            .max_val = mx,
            .rms = static_cast<float>(std::sqrt(sq / static_cast<double>(clamped_s1 - s0))),
        };
    }
    return peaks;
}

std::string formatAudioTrimCommand(int start_frame, int end_frame, double fps,
                                   AudioTrimFormat format) {
    int s = std::max(0, start_frame);
    int e = std::max(0, end_frame);
    if (s > e) {
        std::swap(s, e);
    }
    if (format == AudioTrimFormat::VideoTrim) {
        return "Trim(" + std::to_string(s) + ", " + std::to_string(e) + ")";
    }
    if (format == AudioTrimFormat::VideoTrimPadFalse) {
        return "Trim(" + std::to_string(s) + ", " + std::to_string(e) + ", pad=false)";
    }
    const double safe_fps = (fps > 0.0) ? fps : 24.0;
    const double start_sec = static_cast<double>(s) / safe_fps;
    const double end_sec = static_cast<double>(e + 1) / safe_fps;
    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "AudioTrim(%.3f, %.3f)", start_sec, end_sec);
    return std::string(buf);
}

std::string formatDurationTimecode(double seconds) {
    const double safe = std::max(0.0, seconds);
    const auto total_ms = static_cast<long long>(std::llround(safe * 1000.0));
    const long long ms = total_ms % 1000;
    const long long sec = (total_ms / 1000) % 60;
    const long long min = (total_ms / 60000) % 60;
    const long long hr = total_ms / 3600000;
    char buf[64]{};
    if (hr > 0) {
        std::snprintf(buf, sizeof(buf), "%02lld:%02lld:%02lld.%03lld", hr, min, sec, ms);
    } else {
        std::snprintf(buf, sizeof(buf), "%02lld:%02lld.%03lld", min, sec, ms);
    }
    return std::string(buf);
}

TrimScriptEdit applyTrimCommandToScript(std::string_view script, std::size_t cursor_byte_offset,
                                        std::string_view trim_statement, CropInsertMode mode) {
    TrimScriptEdit edit;
    edit.trim_statement = std::string(trim_statement);
    const std::string_view eol = (script.find("\r\n") != std::string_view::npos) ? "\r\n" : "\n";

    if (mode == CropInsertMode::CopyToClipboard) {
        edit.updated_script = std::string(script);
        edit.new_cursor_offset = std::min(cursor_byte_offset, script.size());
        edit.script_modified = false;
        return edit;
    }

    if (mode == CropInsertMode::AtScriptEnd || mode == CropInsertMode::ReplaceExistingOrEnd) {
        edit.updated_script = std::string(script);
        if (!edit.updated_script.empty() && edit.updated_script.back() != '\n') {
            edit.updated_script.append(eol);
        }
        edit.updated_script.append(edit.trim_statement);
        edit.updated_script.append(eol);
        edit.new_cursor_offset = edit.updated_script.size();
        edit.script_modified = true;
        return edit;
    }

    const std::size_t pos = std::min(cursor_byte_offset, script.size());
    std::string insertion;
    if (pos > 0 && script[pos - 1] != '\n') {
        insertion.append(eol);
    }
    insertion.append(edit.trim_statement);
    if (pos >= script.size() || (script[pos] != '\r' && script[pos] != '\n')) {
        insertion.append(eol);
    }
    edit.updated_script.reserve(script.size() + insertion.size());
    edit.updated_script.append(script.substr(0, pos));
    edit.updated_script.append(insertion);
    edit.updated_script.append(script.substr(pos));
    edit.new_cursor_offset = pos + insertion.size();
    edit.script_modified = true;
    return edit;
}

}  // namespace avsprism::engine
