#include "render/Colorimetry.h"

namespace avsprism::render {

namespace {

ColorMatrix matrixFromAvsProp(std::int64_t code) noexcept {
    switch (code) {
        case 0: return ColorMatrix::Identity;
        case 1: return ColorMatrix::Bt709;
        case 4: return ColorMatrix::Fcc;
        case 5:
        case 6: return ColorMatrix::Bt601;
        case 7: return ColorMatrix::Smpte240M;
        case 8: return ColorMatrix::YCgCo;
        case 9:
        case 10: return ColorMatrix::Bt2020Ncl;
        default: return ColorMatrix::Auto;
    }
}

TransferFunction transferFromAvsProp(std::int64_t code) noexcept {
    switch (code) {
        case 8: return TransferFunction::Linear;
        case 16: return TransferFunction::Pq;
        case 18: return TransferFunction::Hlg;
        default: return TransferFunction::Sdr;
    }
}

ChromaLocation chromaLocFromAvsProp(std::int64_t code) noexcept {
    switch (code) {
        case 0: return ChromaLocation::Left;
        case 1: return ChromaLocation::Center;
        case 2: return ChromaLocation::TopLeft;
        default: return ChromaLocation::Left;
    }
}

void fillYuvMatrix(ColorMatrix matrix, FrameShaderParams& p) noexcept {
    if (matrix == ColorMatrix::YCgCo) {
        // R = Y - Cg + Co, G = Y + Cg, B = Y - Cg - Co
        p.yuv_row0 = {1.0f, -1.0f, 1.0f, 0.0f};
        p.yuv_row1 = {1.0f, 1.0f, 0.0f, 0.0f};
        p.yuv_row2 = {1.0f, -1.0f, -1.0f, 0.0f};
        return;
    }

    double kr = 0.2126;
    double kb = 0.0722;
    switch (matrix) {
        case ColorMatrix::Bt601:
            kr = 0.299;
            kb = 0.114;
            break;
        case ColorMatrix::Bt2020Ncl:
            kr = 0.2627;
            kb = 0.0593;
            break;
        case ColorMatrix::Fcc:
            kr = 0.30;
            kb = 0.11;
            break;
        case ColorMatrix::Smpte240M:
            kr = 0.212;
            kb = 0.087;
            break;
        case ColorMatrix::Bt709:
        default:
            kr = 0.2126;
            kb = 0.0722;
            break;
    }

    const double kg = 1.0 - kr - kb;
    const double r_v = 2.0 * (1.0 - kr);
    const double g_u = -2.0 * kb * (1.0 - kb) / kg;
    const double g_v = -2.0 * kr * (1.0 - kr) / kg;
    const double b_u = 2.0 * (1.0 - kb);

    p.yuv_row0 = {1.0f, 0.0f, static_cast<float>(r_v), 0.0f};
    p.yuv_row1 = {1.0f, static_cast<float>(g_u), static_cast<float>(g_v), 0.0f};
    p.yuv_row2 = {1.0f, static_cast<float>(b_u), 0.0f, 0.0f};
}

}  // namespace

ResolvedColorimetry resolveColorimetry(const avs::FrameBuffer& frame,
                                       const ColorimetryOverrides& overrides) {
    ResolvedColorimetry out;

    if (overrides.matrix != ColorMatrix::Auto) {
        out.matrix = overrides.matrix;
    } else if (frame.format.family == avs::ColorFamily::Rgb) {
        out.matrix = ColorMatrix::Identity;
    } else if (const auto prop = frame.properties.matrix(); prop.has_value()) {
        const auto m = matrixFromAvsProp(*prop);
        out.matrix = (m != ColorMatrix::Auto) ? m : ColorMatrix::Bt709;
    } else {
        out.matrix = (frame.height >= 720 || frame.width >= 1280) ? ColorMatrix::Bt709
                                                                  : ColorMatrix::Bt601;
    }

    if (overrides.range != ColorRange::Auto) {
        out.range = overrides.range;
    } else if (frame.format.family == avs::ColorFamily::Rgb) {
        out.range = ColorRange::Full;
    } else if (const auto prop = frame.properties.colorRange(); prop.has_value()) {
        // ITU-T / AviSynth+: 0 = full range, 1 = limited (TV) range
        out.range = (*prop == 0) ? ColorRange::Full : ColorRange::Limited;
    } else {
        out.range = ColorRange::Limited;
    }

    if (overrides.chroma_location != ChromaLocation::Auto) {
        out.chroma_location = overrides.chroma_location;
    } else if (const auto prop = frame.properties.chromaLocation(); prop.has_value()) {
        out.chroma_location = chromaLocFromAvsProp(*prop);
    } else {
        out.chroma_location = ChromaLocation::Left;
    }

    if (overrides.transfer != TransferFunction::Auto) {
        out.transfer = overrides.transfer;
    } else if (const auto prop = frame.properties.transfer(); prop.has_value()) {
        out.transfer = transferFromAvsProp(*prop);
    } else {
        out.transfer = TransferFunction::Sdr;
    }

    out.is_hdr_source =
        (out.transfer == TransferFunction::Pq || out.transfer == TransferFunction::Hlg);
    return out;
}

FrameShaderParams buildFrameShaderParams(const avs::FrameBuffer& frame,
                                         const ColorimetryOverrides& overrides) {
    FrameShaderParams p;
    const auto resolved = resolveColorimetry(frame, overrides);
    const auto& fmt = frame.format;

    if (fmt.family == avs::ColorFamily::Yuv) {
        fillYuvMatrix(resolved.matrix, p);
    }

    // Scale R16_UNORM (10/12/14-bit integers stored in LSBs) up to [0.0, 1.0].
    float sample_scale = 1.0f;
    if (!fmt.isFloat() && fmt.bytes_per_component == 2 && fmt.bits_per_component < 16) {
        const double max_code = static_cast<double>((1u << fmt.bits_per_component) - 1u);
        sample_scale = static_cast<float>(65535.0 / max_code);
    }

    float y_offset = 0.0f;
    float y_scale = 1.0f;
    float uv_center = fmt.isFloat() ? 0.0f : 0.5f;
    float uv_scale = 1.0f;

    if (fmt.family == avs::ColorFamily::Yuv || fmt.family == avs::ColorFamily::Grey) {
        if (fmt.isFloat()) {
            // AviSynth+ 32-bit float: U/V centered at 0.0; limited range keeps 16..235 / 224 scale.
            uv_center = 0.0f;
            if (resolved.range == ColorRange::Limited) {
                y_offset = static_cast<float>(16.0 / 255.0);
                y_scale = static_cast<float>(255.0 / 219.0);
                uv_scale = static_cast<float>(255.0 / 224.0);
            } else {
                y_offset = 0.0f;
                y_scale = 1.0f;
                uv_scale = 1.0f;
            }
        } else {
            const double max_code = static_cast<double>((1u << fmt.bits_per_component) - 1u);
            const double shift = static_cast<double>(1u << (fmt.bits_per_component - 8u));
            uv_center = static_cast<float>((128.0 * shift) / max_code);
            if (resolved.range == ColorRange::Limited) {
                y_offset = static_cast<float>((16.0 * shift) / max_code);
                y_scale = static_cast<float>(max_code / (219.0 * shift));
                uv_scale = static_cast<float>(max_code / (224.0 * shift));
            }
        }
    }

    // Chroma siting offset in chroma texels for subsampled planar YUV
    float chroma_off_x = 0.0f;
    float chroma_off_y = 0.0f;
    if (fmt.family == avs::ColorFamily::Yuv && fmt.is_planar) {
        const float cw = static_cast<float>(fmt.planeWidth(1, frame.width));
        const float ch = static_cast<float>(fmt.planeHeight(1, frame.height));
        if (cw > 0.0f && fmt.subsampling_w_log2 > 0) {
            if (resolved.chroma_location == ChromaLocation::Left ||
                resolved.chroma_location == ChromaLocation::TopLeft) {
                chroma_off_x = 0.25f / cw;
            }
        }
        if (ch > 0.0f && fmt.subsampling_h_log2 > 0) {
            if (resolved.chroma_location == ChromaLocation::TopLeft) {
                chroma_off_y = 0.25f / ch;
            }
        }
    }

    float format_mode = kShaderFormatPlanarYuv;
    if (fmt.is_yuy2) {
        format_mode = kShaderFormatYuy2;
    } else if (fmt.is_packed) {
        format_mode = kShaderFormatPackedRgb;
    } else if (fmt.family == avs::ColorFamily::Grey) {
        format_mode = kShaderFormatGrey;
    } else if (fmt.family == avs::ColorFamily::Rgb) {
        format_mode = kShaderFormatPlanarRgb;
    }

    p.range_params = {sample_scale, y_offset, y_scale, uv_center};
    p.chroma_params = {uv_scale, chroma_off_x, chroma_off_y, fmt.has_alpha ? 1.0f : 0.0f};
    p.frame_info = {static_cast<float>(frame.width), static_cast<float>(frame.height), format_mode,
                    fmt.is_bottom_up ? 1.0f : 0.0f};
    p.hdr_params = {
        static_cast<float>(resolved.transfer),
        static_cast<float>(resolved.is_hdr_source ? overrides.tone_map : ToneMapMode::Off),
        overrides.hdr_peak_nits,
        overrides.sdr_target_nits,
    };
    p.view_params = {
        static_cast<float>(overrides.channel_view),
        overrides.output_hdr10 ? 1.0f : 0.0f,
        0.0f,
        0.5f,
    };
    return p;
}

}  // namespace avsprism::render
