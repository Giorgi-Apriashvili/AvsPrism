#pragma once

#include "avs/FrameBuffer.h"

#include <array>
#include <cstdint>

namespace avsprism::render {

enum class ColorMatrix : std::uint8_t {
    Auto = 0,
    Bt709,
    Bt601,
    Bt2020Ncl,
    Smpte240M,
    Fcc,
    YCgCo,
    Identity,
};

enum class ColorRange : std::uint8_t {
    Auto = 0,
    Limited,
    Full,
};

enum class ChromaLocation : std::uint8_t {
    Auto = 0,
    Left,
    Center,
    TopLeft,
};

enum class TransferFunction : std::uint8_t {
    Auto = 0,
    Sdr,
    Pq,
    Hlg,
    Linear,
};

enum class ToneMapMode : std::uint8_t {
    Off = 0,
    Bt2390,
    Hable,
    Reinhard,
};

enum class HdrOutputMode : std::uint8_t {
    Auto = 0,
    ForceSdr,
    ForceHdr10,
};

enum class ChannelView : std::uint8_t {
    Composite = 0,
    Plane0,
    Plane1,
    Plane2,
    Alpha,
};

enum class CompareMode : std::uint8_t {
    Single = 0,
    SplitWipe,
    SideBySide,
    DiffHeatmap,
};

struct ColorimetryOverrides {
    ColorMatrix matrix = ColorMatrix::Auto;
    ColorRange range = ColorRange::Auto;
    ChromaLocation chroma_location = ChromaLocation::Auto;
    TransferFunction transfer = TransferFunction::Auto;
    ToneMapMode tone_map = ToneMapMode::Bt2390;
    HdrOutputMode hdr_output_mode = HdrOutputMode::Auto;
    ChannelView channel_view = ChannelView::Composite;
    float hdr_peak_nits = 1000.0f;
    float sdr_target_nits = 203.0f;
    bool output_hdr10 = false;
    bool show_alpha_checkerboard = false;
};

struct ResolvedColorimetry {
    ColorMatrix matrix = ColorMatrix::Bt709;
    ColorRange range = ColorRange::Limited;
    ChromaLocation chroma_location = ChromaLocation::Left;
    TransferFunction transfer = TransferFunction::Sdr;
    bool is_hdr_source = false;
};

// Matches HLSL cbuffer FrameParams (16-byte aligned 192-byte layout).
struct FrameShaderParams {
    std::array<float, 4> yuv_row0 = {1.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> yuv_row1 = {0.0f, 1.0f, 0.0f, 0.0f};
    std::array<float, 4> yuv_row2 = {0.0f, 0.0f, 1.0f, 0.0f};

    // x: sample_scale (e.g. 65535/1023 for 10-bit), y: y_offset, z: y_scale, w: uv_center
    std::array<float, 4> range_params = {1.0f, 0.0f, 1.0f, 0.5f};
    // x: uv_scale, y: chroma_offset_u, z: chroma_offset_v, w: has_alpha (0/1)
    std::array<float, 4> chroma_params = {1.0f, 0.0f, 0.0f, 0.0f};
    // x: width, y: height, z: format_mode, w: flip_y (0/1)
    std::array<float, 4> frame_info = {1.0f, 1.0f, 0.0f, 0.0f};
    // x: transfer_mode, y: tonemap_mode, z: hdr_peak_nits, w: sdr_target_nits
    std::array<float, 4> hdr_params = {0.0f, 0.0f, 1000.0f, 203.0f};
    // x: channel_view, y: output_hdr10, z: compare_mode, w: split_pos
    std::array<float, 4> view_params = {0.0f, 0.0f, 0.0f, 0.5f};
    // x: uv_scale_x, y: uv_scale_y, z: uv_bias_x, w: uv_bias_y
    std::array<float, 4> viewport_uv = {1.0f, 1.0f, 0.0f, 0.0f};
    // x: zoom_factor, y: diff_gain, z: bitmask flags, w: viewport_width
    std::array<float, 4> extra_params = {1.0f, 8.0f, 0.0f, 1.0f};
    // x: left_px, y: top_px, z: right_edge_px (width - right), w: bottom_edge_px (height - bottom)
    std::array<float, 4> crop_rect = {0.0f, 0.0f, 0.0f, 0.0f};
    // x: viewport_height, y: split_handle_pos (0..1), z: dpi_scale, w: overlay state bitmask
    std::array<float, 4> overlay_params = {1.0f, 0.5f, 1.0f, 0.0f};
};
static_assert(sizeof(FrameShaderParams) % 16 == 0, "D3D11 cbuffer must be 16-byte aligned");

// Format mode codes passed in FrameShaderParams::frame_info.z
inline constexpr float kShaderFormatPlanarYuv = 0.0f;
inline constexpr float kShaderFormatPlanarRgb = 1.0f;
inline constexpr float kShaderFormatGrey = 2.0f;
inline constexpr float kShaderFormatPackedRgb = 3.0f;
inline constexpr float kShaderFormatYuy2 = 4.0f;

[[nodiscard]] ResolvedColorimetry resolveColorimetry(const avs::FrameBuffer& frame,
                                                     const ColorimetryOverrides& overrides = {});

[[nodiscard]] FrameShaderParams buildFrameShaderParams(
    const avs::FrameBuffer& frame, const ColorimetryOverrides& overrides = {});

}  // namespace avsprism::render
