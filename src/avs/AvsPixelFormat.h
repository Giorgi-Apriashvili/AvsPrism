#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace avsprism::avs {

enum class ColorFamily : std::uint8_t {
    Unknown = 0,
    Yuv,
    Rgb,
    Grey,
};

enum class SampleFormat : std::uint8_t {
    Unknown = 0,
    UnsignedInt,
    Float,
};

struct PixelFormatInfo {
    int avs_pixel_type = 0;
    std::string_view name = "Unknown";
    ColorFamily family = ColorFamily::Unknown;
    SampleFormat sample_format = SampleFormat::Unknown;
    std::uint8_t bits_per_component = 0;
    std::uint8_t bytes_per_component = 0;
    std::uint8_t num_components = 0;
    std::uint8_t num_planes = 0;
    std::uint8_t subsampling_w_log2 = 0;
    std::uint8_t subsampling_h_log2 = 0;
    bool is_planar = false;
    bool is_packed = false;
    bool has_alpha = false;
    bool is_bottom_up = false;
    bool is_yuy2 = false;
    std::array<int, 4> avs_plane_ids = {0, 0, 0, 0};

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return family != ColorFamily::Unknown && num_planes > 0 && bits_per_component > 0;
    }

    [[nodiscard]] constexpr bool isFloat() const noexcept {
        return sample_format == SampleFormat::Float;
    }

    [[nodiscard]] constexpr int planeWidth(int plane_index, int frame_width) const noexcept {
        if (plane_index < 0 || plane_index >= static_cast<int>(num_planes) || frame_width <= 0) {
            return 0;
        }
        if (family == ColorFamily::Yuv && is_planar && (plane_index == 1 || plane_index == 2)) {
            return frame_width >> subsampling_w_log2;
        }
        return frame_width;
    }

    [[nodiscard]] constexpr int planeHeight(int plane_index, int frame_height) const noexcept {
        if (plane_index < 0 || plane_index >= static_cast<int>(num_planes) || frame_height <= 0) {
            return 0;
        }
        if (family == ColorFamily::Yuv && is_planar && (plane_index == 1 || plane_index == 2)) {
            return frame_height >> subsampling_h_log2;
        }
        return frame_height;
    }

    [[nodiscard]] constexpr int planeRowBytes(int plane_index, int frame_width) const noexcept {
        const int w = planeWidth(plane_index, frame_width);
        if (w <= 0) {
            return 0;
        }
        if (is_planar) {
            return w * static_cast<int>(bytes_per_component);
        }
        if (is_yuy2) {
            return w * 2;
        }
        return w * static_cast<int>(num_components) * static_cast<int>(bytes_per_component);
    }
};

[[nodiscard]] PixelFormatInfo describePixelFormat(int avs_pixel_type) noexcept;
[[nodiscard]] std::string_view audioSampleTypeName(int avs_sample_type) noexcept;
[[nodiscard]] int audioSampleByteSize(int avs_sample_type) noexcept;

}  // namespace avsprism::avs
