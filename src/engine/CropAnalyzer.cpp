#include "engine/CropAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace avsprism::engine {

namespace {

std::uint16_t readU16(const std::uint8_t* p) noexcept {
    std::uint16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

float readF32(const std::uint8_t* p) noexcept {
    float v = 0.0f;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

struct LumaContext {
    const avs::FrameBuffer* frame = nullptr;
    bool limited_range = false;
    float black_level = 0.0f;
    float inv_span = 1.0f;
};

LumaContext makeLumaContext(const avs::FrameBuffer& frame) noexcept {
    LumaContext ctx;
    ctx.frame = &frame;
    const auto& fmt = frame.format;

    if (fmt.family == avs::ColorFamily::Rgb || fmt.isFloat()) {
        ctx.limited_range = false;
        ctx.black_level = 0.0f;
        const float max_v = fmt.isFloat() ? 1.0f : static_cast<float>((1U << fmt.bits_per_component) - 1U);
        ctx.inv_span = (max_v > 0.0f) ? (1.0f / max_v) : 1.0f;
        return ctx;
    }

    // YUV or Grey integer format
    const auto prop_range = frame.properties.colorRange();
    // AviSynth/FFmpeg _ColorRange: 0 = full (PC), 1 = limited (TV)
    ctx.limited_range = prop_range.has_value() ? (*prop_range != 0) : (fmt.family == avs::ColorFamily::Yuv);
    if (ctx.limited_range && fmt.bits_per_component >= 8) {
        const unsigned shift = static_cast<unsigned>(fmt.bits_per_component - 8);
        ctx.black_level = static_cast<float>(16U << shift);
        const float span = static_cast<float>(219U << shift);
        ctx.inv_span = (span > 0.0f) ? (1.0f / span) : 1.0f;
    } else {
        ctx.black_level = 0.0f;
        const float max_v = static_cast<float>((1U << fmt.bits_per_component) - 1U);
        ctx.inv_span = (max_v > 0.0f) ? (1.0f / max_v) : 1.0f;
    }
    return ctx;
}

// Fast normalized [0..1] luma sample at logical image coordinate (x, y) where y=0 is top.
float sampleNormalizedLuma(const LumaContext& ctx, int x, int y) noexcept {
    const auto& frame = *ctx.frame;
    const auto& fmt = frame.format;

    if (fmt.is_planar) {
        if (fmt.family == avs::ColorFamily::Rgb) {
            const std::uint8_t* r_row = frame.planeRow(0, y);
            const std::uint8_t* g_row = frame.planeRow(1, y);
            const std::uint8_t* b_row = frame.planeRow(2, y);
            if (!r_row || !g_row || !b_row) {
                return 0.0f;
            }
            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;
            if (fmt.bytes_per_component == 1) {
                r = static_cast<float>(r_row[x]) * ctx.inv_span;
                g = static_cast<float>(g_row[x]) * ctx.inv_span;
                b = static_cast<float>(b_row[x]) * ctx.inv_span;
            } else if (fmt.bytes_per_component == 2) {
                const std::size_t off = static_cast<std::size_t>(x) * 2U;
                r = static_cast<float>(readU16(r_row + off)) * ctx.inv_span;
                g = static_cast<float>(readU16(g_row + off)) * ctx.inv_span;
                b = static_cast<float>(readU16(b_row + off)) * ctx.inv_span;
            } else if (fmt.bytes_per_component == 4) {
                const std::size_t off = static_cast<std::size_t>(x) * 4U;
                r = readF32(r_row + off);
                g = readF32(g_row + off);
                b = readF32(b_row + off);
            }
            return std::max(0.0f, 0.2126f * r + 0.7152f * g + 0.0722f * b);
        }

        // Planar YUV / Greyscale: Plane 0 is luma Y
        const std::uint8_t* y_row = frame.planeRow(0, y);
        if (!y_row) {
            return 0.0f;
        }
        float raw = 0.0f;
        if (fmt.bytes_per_component == 1) {
            raw = static_cast<float>(y_row[x]);
        } else if (fmt.bytes_per_component == 2) {
            raw = static_cast<float>(readU16(y_row + static_cast<std::size_t>(x) * 2U));
        } else if (fmt.bytes_per_component == 4) {
            raw = readF32(y_row + static_cast<std::size_t>(x) * 4U);
        }
        return std::max(0.0f, (raw - ctx.black_level) * ctx.inv_span);
    }

    // Packed formats
    const int src_y = fmt.is_bottom_up ? (frame.height - 1 - y) : y;
    const std::uint8_t* row = frame.planeRow(0, src_y);
    if (!row) {
        return 0.0f;
    }

    if (fmt.is_yuy2) {
        const float raw = static_cast<float>(row[static_cast<std::size_t>(x) * 2U]);
        return std::max(0.0f, (raw - ctx.black_level) * ctx.inv_span);
    }

    // Packed BGR24 / BGR32 / BGR48 / BGR64
    if (fmt.bytes_per_component == 1) {
        const std::uint8_t* px = row + static_cast<std::size_t>(x) * fmt.num_components;
        const float b = static_cast<float>(px[0]) * ctx.inv_span;
        const float g = static_cast<float>(px[1]) * ctx.inv_span;
        const float r = static_cast<float>(px[2]) * ctx.inv_span;
        return 0.2126f * r + 0.7152f * g + 0.0722f * b;
    }
    if (fmt.bytes_per_component == 2) {
        const std::uint8_t* px = row + static_cast<std::size_t>(x) * fmt.num_components * 2U;
        const float b = static_cast<float>(readU16(px + 0)) * ctx.inv_span;
        const float g = static_cast<float>(readU16(px + 2)) * ctx.inv_span;
        const float r = static_cast<float>(readU16(px + 4)) * ctx.inv_span;
        return 0.2126f * r + 0.7152f * g + 0.0722f * b;
    }
    return 0.0f;
}

bool rowHasContent(const LumaContext& ctx, int y, float threshold) noexcept {
    const int w = ctx.frame->width;
    const int min_hits = std::max(1, w / 120);
    const float peak_thresh = threshold * 2.5f;
    int hits = 0;
    for (int x = 0; x < w; ++x) {
        const float luma = sampleNormalizedLuma(ctx, x, y);
        if (luma >= peak_thresh) {
            return true;
        }
        if (luma > threshold) {
            if (++hits >= min_hits) {
                return true;
            }
        }
    }
    return false;
}

bool colHasContent(const LumaContext& ctx, int x, int y_start, int y_end, float threshold) noexcept {
    const int span = std::max(1, y_end - y_start + 1);
    const int min_hits = std::max(1, span / 120);
    const float peak_thresh = threshold * 2.5f;
    int hits = 0;
    for (int y = y_start; y <= y_end; ++y) {
        const float luma = sampleNormalizedLuma(ctx, x, y);
        if (luma >= peak_thresh) {
            return true;
        }
        if (luma > threshold) {
            if (++hits >= min_hits) {
                return true;
            }
        }
    }
    return false;
}

int roundUpToMultiple(int value, int step) noexcept {
    if (step <= 1 || value <= 0) {
        return std::max(0, value);
    }
    return ((value + step - 1) / step) * step;
}

void alignAxisMargins(int& a, int& b, int dim, int target_mod, int chroma_step) noexcept {
    if (dim <= 0) {
        a = b = 0;
        return;
    }
    a = std::clamp(a, 0, dim - 1);
    b = std::clamp(b, 0, std::max(0, dim - 1 - a));

    if (target_mod <= 1) {
        return;
    }
    // Do not invent artificial crop margins on an axis with zero detected bars.
    if (a == 0 && b == 0) {
        return;
    }

    const int eff_step = (target_mod >= chroma_step && chroma_step > 1) ? chroma_step : 1;
    if (eff_step > 1) {
        a = roundUpToMultiple(a, eff_step);
        b = roundUpToMultiple(b, eff_step);
    }

    if (a + b >= dim) {
        a = b = 0;
        return;
    }

    int out_dim = dim - a - b;
    const int rem = out_dim % target_mod;
    if (rem != 0 && out_dim > target_mod) {
        // Crop `rem` additional pixels (inward) so residual bar edge ringing is cleanly removed
        // and output dimension is an exact multiple of target_mod.
        int add_a = 0;
        int add_b = 0;
        if (a > 0 && b > 0) {
            const int units = rem / eff_step;
            const int half_units = units / 2;
            add_a = half_units * eff_step;
            add_b = rem - add_a;
            // If rem wasn't divisible by eff_step, round add_b cleanly while preserving total rem
            if (eff_step > 1 && (add_b % eff_step) != 0) {
                add_a = 0;
                add_b = rem;
            }
        } else if (a > 0) {
            add_a = rem;
        } else {
            add_b = rem;
        }

        if (a + add_a + b + add_b < dim) {
            a += add_a;
            b += add_b;
        }
    }

    out_dim = dim - a - b;
    if (out_dim < std::min(dim, target_mod)) {
        a = b = 0;
    }
}

}  // namespace

CropAlignmentRequirement requiredAlignmentForFormat(const avs::PixelFormatInfo& fmt) noexcept {
    if (!fmt.isValid() || fmt.family != avs::ColorFamily::Yuv) {
        return {1, 1};
    }
    if (fmt.is_yuy2) {
        return {2, 1};
    }
    if (fmt.is_planar) {
        return {1 << fmt.subsampling_w_log2, 1 << fmt.subsampling_h_log2};
    }
    return {1, 1};
}

int dimensionModulus(int value) noexcept {
    if (value <= 0) {
        return 1;
    }
    for (int m : {16, 8, 4, 2}) {
        if ((value % m) == 0) {
            return m;
        }
    }
    return 1;
}

bool satisfiesFormatAlignment(const CropMargins& margins, int frame_w, int frame_h,
                              const avs::PixelFormatInfo& fmt) noexcept {
    const auto req = requiredAlignmentForFormat(fmt);
    const int cw = margins.croppedWidth(frame_w);
    const int ch = margins.croppedHeight(frame_h);
    if (cw <= 0 || ch <= 0) {
        return false;
    }
    return (margins.left % req.x_mod == 0) && (margins.right % req.x_mod == 0) &&
           (cw % req.x_mod == 0) && (margins.top % req.y_mod == 0) &&
           (margins.bottom % req.y_mod == 0) && (ch % req.y_mod == 0);
}

CropMargins clampCropMargins(CropMargins margins, int frame_w, int frame_h) noexcept {
    if (frame_w <= 0 || frame_h <= 0) {
        return {};
    }
    margins.left = std::clamp(margins.left, 0, frame_w - 1);
    margins.right = std::clamp(margins.right, 0, std::max(0, frame_w - 1 - margins.left));
    margins.top = std::clamp(margins.top, 0, frame_h - 1);
    margins.bottom = std::clamp(margins.bottom, 0, std::max(0, frame_h - 1 - margins.top));
    return margins;
}

CropMargins alignCropMargins(CropMargins raw, int frame_w, int frame_h, int target_mod,
                             const avs::PixelFormatInfo& fmt) noexcept {
    CropMargins out = clampCropMargins(raw, frame_w, frame_h);
    const int mod = std::max(1, target_mod);
    const auto req = requiredAlignmentForFormat(fmt);
    alignAxisMargins(out.left, out.right, frame_w, mod, req.x_mod);
    alignAxisMargins(out.top, out.bottom, frame_h, mod, req.y_mod);
    return out;
}

std::vector<int> selectSampleFrames(int total_frames, int sample_count, int current_frame) {
    std::vector<int> out;
    if (total_frames <= 0) {
        return out;
    }
    const int count = std::max(1, sample_count);
    const int clamped_cur = std::clamp(current_frame, 0, total_frames - 1);
    if (count == 1 || total_frames == 1) {
        out.push_back(clamped_cur);
        return out;
    }
    if (count >= total_frames) {
        out.reserve(static_cast<std::size_t>(total_frames));
        for (int i = 0; i < total_frames; ++i) {
            out.push_back(i);
        }
        return out;
    }

    int start = total_frames / 20;
    int end = total_frames - 1 - (total_frames / 20);
    if (end - start < count - 1) {
        start = 0;
        end = total_frames - 1;
    }

    out.reserve(static_cast<std::size_t>(count));
    const double span = static_cast<double>(end - start);
    const double denom = static_cast<double>(count - 1);
    for (int i = 0; i < count; ++i) {
        const int f = start + static_cast<int>(std::llround(span * static_cast<double>(i) / denom));
        const int clamped = std::clamp(f, 0, total_frames - 1);
        if (out.empty() || out.back() != clamped) {
            out.push_back(clamped);
        }
    }
    return out;
}

FrameCropSample analyzeFrameCrop(const avs::FrameBuffer& frame, float luma_threshold) {
    FrameCropSample sample;
    if (!frame.isValid()) {
        return sample;
    }
    sample.frame_width = frame.width;
    sample.frame_height = frame.height;

    const LumaContext ctx = makeLumaContext(frame);
    const float thresh = std::clamp(luma_threshold, 0.005f, 0.95f);

    int top = 0;
    while (top < frame.height && !rowHasContent(ctx, top, thresh)) {
        ++top;
    }
    if (top >= frame.height) {
        sample.has_content = false;
        return sample;
    }

    int bottom_y = frame.height - 1;
    while (bottom_y > top && !rowHasContent(ctx, bottom_y, thresh)) {
        --bottom_y;
    }

    int left = 0;
    while (left < frame.width && !colHasContent(ctx, left, top, bottom_y, thresh)) {
        ++left;
    }
    if (left >= frame.width) {
        sample.has_content = false;
        return sample;
    }

    int right_x = frame.width - 1;
    while (right_x > left && !colHasContent(ctx, right_x, top, bottom_y, thresh)) {
        --right_x;
    }

    sample.margins = CropMargins{
        .left = left,
        .top = top,
        .right = frame.width - 1 - right_x,
        .bottom = frame.height - 1 - bottom_y,
    };
    sample.has_content = true;
    return sample;
}

AutocropSummary combineAutocropSamples(const std::vector<FrameCropSample>& samples, int frame_w,
                                       int frame_h, int target_mod,
                                       const avs::PixelFormatInfo& fmt) {
    AutocropSummary res;
    res.frame_width = frame_w;
    res.frame_height = frame_h;
    res.analyzed_frames = static_cast<int>(samples.size());
    if (frame_w <= 0 || frame_h <= 0) {
        return res;
    }

    bool any = false;
    CropMargins combined{frame_w, frame_h, frame_w, frame_h};
    for (const auto& s : samples) {
        if (!s.has_content) {
            continue;
        }
        ++res.content_frames;
        if (!any) {
            combined = s.margins;
            any = true;
        } else {
            combined.left = std::min(combined.left, s.margins.left);
            combined.top = std::min(combined.top, s.margins.top);
            combined.right = std::min(combined.right, s.margins.right);
            combined.bottom = std::min(combined.bottom, s.margins.bottom);
        }
    }

    if (!any) {
        res.valid = false;
        res.margins = {};
        return res;
    }

    res.margins = alignCropMargins(combined, frame_w, frame_h, target_mod, fmt);
    res.valid = true;
    return res;
}

}  // namespace avsprism::engine
