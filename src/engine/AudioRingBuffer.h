#pragma once

#include <avisynth_c.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace avsprism::engine {

// Lock-free single-producer / single-consumer (SPSC) ring buffer for interleaved float32 audio.
class AudioRingBuffer final {
public:
    explicit AudioRingBuffer(std::size_t min_capacity_floats = 65536) {
        const std::size_t cap = std::bit_ceil(std::max<std::size_t>(min_capacity_floats, 1024));
        buf_.resize(cap, 0.0f);
        mask_ = cap - 1;
    }

    void clear() noexcept {
        read_pos_.store(0, std::memory_order_release);
        write_pos_.store(0, std::memory_order_release);
    }

    [[nodiscard]] std::size_t capacity() const noexcept { return buf_.size(); }

    [[nodiscard]] std::size_t availableRead() const noexcept {
        const std::size_t w = write_pos_.load(std::memory_order_acquire);
        const std::size_t r = read_pos_.load(std::memory_order_relaxed);
        return w - r;
    }

    [[nodiscard]] std::size_t availableWrite() const noexcept {
        const std::size_t r = read_pos_.load(std::memory_order_acquire);
        const std::size_t w = write_pos_.load(std::memory_order_relaxed);
        return buf_.size() - (w - r);
    }

    std::size_t write(std::span<const float> src) noexcept {
        const std::size_t r = read_pos_.load(std::memory_order_acquire);
        const std::size_t w = write_pos_.load(std::memory_order_relaxed);
        const std::size_t free_space = buf_.size() - (w - r);
        const std::size_t count = std::min(src.size(), free_space);
        if (count == 0) {
            return 0;
        }
        const std::size_t idx = w & mask_;
        const std::size_t first = std::min(count, buf_.size() - idx);
        std::memcpy(buf_.data() + idx, src.data(), first * sizeof(float));
        if (count > first) {
            std::memcpy(buf_.data(), src.data() + first, (count - first) * sizeof(float));
        }
        write_pos_.store(w + count, std::memory_order_release);
        return count;
    }

    std::size_t read(std::span<float> dst) noexcept {
        const std::size_t w = write_pos_.load(std::memory_order_acquire);
        const std::size_t r = read_pos_.load(std::memory_order_relaxed);
        const std::size_t avail = w - r;
        const std::size_t count = std::min(dst.size(), avail);
        if (count == 0) {
            return 0;
        }
        const std::size_t idx = r & mask_;
        const std::size_t first = std::min(count, buf_.size() - idx);
        std::memcpy(dst.data(), buf_.data() + idx, first * sizeof(float));
        if (count > first) {
            std::memcpy(dst.data() + first, buf_.data(), (count - first) * sizeof(float));
        }
        read_pos_.store(r + count, std::memory_order_release);
        return count;
    }

private:
    std::vector<float> buf_;
    std::size_t mask_ = 0;
    std::atomic<std::size_t> write_pos_{0};
    std::uint8_t cacheline_pad_[64]{};  // Avoids false sharing without MSVC C4324 warning
    std::atomic<std::size_t> read_pos_{0};
};

// Converts raw interleaved AviSynth+ PCM (8u/16s/24s/32s/32f) to interleaved float32,
// mapping channels to dst_channels and linearly resampling when src_rate != dst_rate.
inline void convertAvsAudioToFloat32(const std::uint8_t* src_bytes, int src_frames,
                                     int src_channels, int avs_sample_type, int src_rate,
                                     int dst_channels, int dst_rate,
                                     std::vector<float>& out_interleaved) {
    out_interleaved.clear();
    if (src_bytes == nullptr || src_frames <= 0 || src_channels <= 0 || dst_channels <= 0 ||
        src_rate <= 0 || dst_rate <= 0) {
        return;
    }

    // Step 1: decode source frames into float32 at src_channels
    const std::size_t total_src = static_cast<std::size_t>(src_frames) * src_channels;
    std::vector<float> decoded(total_src, 0.0f);

    switch (avs_sample_type) {
        case AVS_SAMPLE_INT8:
            for (std::size_t i = 0; i < total_src; ++i) {
                decoded[i] = (static_cast<float>(src_bytes[i]) - 128.0f) / 128.0f;
            }
            break;
        case AVS_SAMPLE_INT16: {
            const auto* s16 = reinterpret_cast<const std::int16_t*>(src_bytes);
            for (std::size_t i = 0; i < total_src; ++i) {
                decoded[i] = static_cast<float>(s16[i]) / 32768.0f;
            }
            break;
        }
        case AVS_SAMPLE_INT24:
            for (std::size_t i = 0; i < total_src; ++i) {
                const std::uint8_t* p = src_bytes + i * 3U;
                std::int32_t v = static_cast<std::int32_t>(p[0]) |
                                 (static_cast<std::int32_t>(p[1]) << 8) |
                                 (static_cast<std::int32_t>(static_cast<std::int8_t>(p[2])) << 16);
                decoded[i] = static_cast<float>(v) / 8388608.0f;
            }
            break;
        case AVS_SAMPLE_INT32: {
            const auto* s32 = reinterpret_cast<const std::int32_t*>(src_bytes);
            for (std::size_t i = 0; i < total_src; ++i) {
                decoded[i] = static_cast<float>(static_cast<double>(s32[i]) / 2147483648.0);
            }
            break;
        }
        case AVS_SAMPLE_FLOAT:
        default:
            std::memcpy(decoded.data(), src_bytes, total_src * sizeof(float));
            break;
    }

    // Step 2: channel map + resample to dst_channels @ dst_rate
    const int dst_frames =
        (src_rate == dst_rate)
            ? src_frames
            : std::max(1, static_cast<int>(std::llround(
                              static_cast<double>(src_frames) * dst_rate / src_rate)));
    out_interleaved.resize(static_cast<std::size_t>(dst_frames) * dst_channels, 0.0f);

    const double ratio = static_cast<double>(src_rate) / static_cast<double>(dst_rate);
    for (int f = 0; f < dst_frames; ++f) {
        const double src_pos = (src_rate == dst_rate) ? static_cast<double>(f) : (f * ratio);
        const int i0 = std::clamp(static_cast<int>(src_pos), 0, src_frames - 1);
        const int i1 = std::min(i0 + 1, src_frames - 1);
        const float frac = static_cast<float>(src_pos - i0);

        auto sampleAt = [&](int ch) -> float {
            const int sc = std::min(ch, src_channels - 1);
            const float v0 = decoded[static_cast<std::size_t>(i0) * src_channels + sc];
            const float v1 = decoded[static_cast<std::size_t>(i1) * src_channels + sc];
            return v0 + (v1 - v0) * frac;
        };

        float* out_row = out_interleaved.data() + static_cast<std::size_t>(f) * dst_channels;
        if (src_channels == 1) {
            const float m = sampleAt(0);
            for (int c = 0; c < dst_channels; ++c) {
                out_row[c] = m;
            }
        } else if (src_channels > dst_channels && dst_channels == 2) {
            // Simple clean multichannel -> stereo fold-down (FL/FR + 0.707*FC)
            const float fc = (src_channels >= 3) ? (0.7071f * sampleAt(2)) : 0.0f;
            out_row[0] = std::clamp(sampleAt(0) + fc, -1.0f, 1.0f);
            out_row[1] = std::clamp(sampleAt(1) + fc, -1.0f, 1.0f);
        } else {
            for (int c = 0; c < dst_channels; ++c) {
                out_row[c] = (c < src_channels) ? sampleAt(c) : 0.0f;
            }
        }
    }
}

}  // namespace avsprism::engine
