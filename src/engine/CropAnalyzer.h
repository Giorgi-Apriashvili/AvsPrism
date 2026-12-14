#pragma once

#include "avs/AvsPixelFormat.h"
#include "avs/FrameBuffer.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace avsprism::engine {

struct CropMargins {
    int left = 0;
    int top = 0;
    int right = 0;   // positive pixels removed from right edge (emitted as -right)
    int bottom = 0;  // positive pixels removed from bottom edge (emitted as -bottom)

    bool operator==(const CropMargins&) const noexcept = default;

    [[nodiscard]] bool isZero() const noexcept {
        return left == 0 && top == 0 && right == 0 && bottom == 0;
    }
    [[nodiscard]] int croppedWidth(int frame_w) const noexcept {
        return frame_w > (left + right) ? (frame_w - left - right) : 0;
    }
    [[nodiscard]] int croppedHeight(int frame_h) const noexcept {
        return frame_h > (top + bottom) ? (frame_h - top - bottom) : 0;
    }
};

enum class CropInsertMode : std::uint8_t {
    AtScriptEnd = 0,
    AtCursor = 1,
    ReplaceExistingOrEnd = 2,
    CopyToClipboard = 3,
};

struct CropAlignmentRequirement {
    int x_mod = 1;
    int y_mod = 1;
};

struct FrameCropSample {
    CropMargins margins;
    int frame_width = 0;
    int frame_height = 0;
    bool has_content = false;
};

struct AutocropSummary {
    CropMargins margins;
    int frame_width = 0;
    int frame_height = 0;
    int analyzed_frames = 0;
    int content_frames = 0;
    bool valid = false;
};

struct CropScriptEdit {
    std::string updated_script;
    std::string crop_statement;
    std::size_t new_cursor_offset = 0;
    bool script_modified = false;
    bool replaced_existing = false;
};

// Returns required horizontal/vertical crop divisibility for AviSynth+ chroma subsampling
// (e.g. {2, 2} for YV12/YUV420, {2, 1} for YV16/YUY2, {4, 1} for YV411, {1, 1} for RGB/YV24).
[[nodiscard]] CropAlignmentRequirement requiredAlignmentForFormat(
    const avs::PixelFormatInfo& fmt) noexcept;

// Returns the highest power-of-two modulus up to 16 dividing `value` (1, 2, 4, 8, or 16).
[[nodiscard]] int dimensionModulus(int value) noexcept;

// Checks whether margins satisfy AviSynth+ chroma alignment requirements for `fmt`.
[[nodiscard]] bool satisfiesFormatAlignment(const CropMargins& margins, int frame_w, int frame_h,
                                            const avs::PixelFormatInfo& fmt) noexcept;

// Clamps margins so 0 <= left,top,right,bottom and remaining frame is at least 1x1.
[[nodiscard]] CropMargins clampCropMargins(CropMargins margins, int frame_w, int frame_h) noexcept;

// Aligns detected crop margins so the resulting cropped width/height are multiples of
// `target_mod` (for axes with non-zero bars) while respecting format chroma alignment.
[[nodiscard]] CropMargins alignCropMargins(CropMargins raw, int frame_w, int frame_h,
                                           int target_mod,
                                           const avs::PixelFormatInfo& fmt = {}) noexcept;

// Formats standard AviSynth+ call: Crop(left, top, -right, -bottom) (with 0 emitted as 0).
[[nodiscard]] std::string formatCropCall(const CropMargins& margins);

// Selects sorted, unique sample frame indices evenly distributed across [5%, 95%] of the clip.
[[nodiscard]] std::vector<int> selectSampleFrames(int total_frames, int sample_count,
                                                  int current_frame = 0);

// Detects non-black active picture margins for a single frame across all AviSynth+ formats
// (Planar YUV/RGB/Grey 8-16 bit & 32-bit float, Packed YUY2, Packed bottom-up BGR24/32/48/64).
[[nodiscard]] FrameCropSample analyzeFrameCrop(const avs::FrameBuffer& frame,
                                               float luma_threshold = 0.08f);

// Combines multi-frame crop samples by taking the minimum margin across all frames with content,
// then aligns to `target_mod` and `fmt`.
[[nodiscard]] AutocropSummary combineAutocropSamples(const std::vector<FrameCropSample>& samples,
                                                     int frame_w, int frame_h, int target_mod,
                                                     const avs::PixelFormatInfo& fmt = {});

// Finds the byte span [start, end) of the last uncommented `Crop(...)` call in `script`.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> findLastCropCallSpan(
    std::string_view script);

// Applies `Crop(...)` to `script` according to `mode`.
[[nodiscard]] CropScriptEdit applyCropCommandToScript(std::string_view script,
                                                      std::size_t cursor_byte_offset,
                                                      const CropMargins& margins,
                                                      CropInsertMode mode);

}  // namespace avsprism::engine
