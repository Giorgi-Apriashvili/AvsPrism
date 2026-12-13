#include "avs/AvsPixelFormat.h"

#include <avisynth_c_loader.h>

namespace avsprism::avs {

namespace {

constexpr std::uint8_t extractBitsPerComponent(int pixel_type) noexcept {
    switch (pixel_type & AVS_CS_SAMPLE_BITS_MASK) {
        case AVS_CS_SAMPLE_BITS_8: return 8;
        case AVS_CS_SAMPLE_BITS_10: return 10;
        case AVS_CS_SAMPLE_BITS_12: return 12;
        case AVS_CS_SAMPLE_BITS_14: return 14;
        case AVS_CS_SAMPLE_BITS_16: return 16;
        case AVS_CS_SAMPLE_BITS_32: return 32;
        default: return 0;
    }
}

constexpr std::uint8_t bytesForBits(std::uint8_t bits) noexcept {
    if (bits == 8) {
        return 1;
    }
    if (bits >= 10 && bits <= 16) {
        return 2;
    }
    if (bits == 32) {
        return 4;
    }
    return 0;
}

constexpr std::string_view yuvFormatName(int sub_w, int sub_h, bool alpha,
                                         std::uint8_t bits, bool is_i420) noexcept {
    if (is_i420 && !alpha && bits == 8) {
        return "I420";
    }
    if (sub_w == 0 && sub_h == 0) {
        if (!alpha) {
            switch (bits) {
                case 8: return "YV24";
                case 10: return "YUV444P10";
                case 12: return "YUV444P12";
                case 14: return "YUV444P14";
                case 16: return "YUV444P16";
                case 32: return "YUV444PS";
                default: return "YUV444";
            }
        }
        switch (bits) {
            case 8: return "YUVA444";
            case 10: return "YUVA444P10";
            case 12: return "YUVA444P12";
            case 14: return "YUVA444P14";
            case 16: return "YUVA444P16";
            case 32: return "YUVA444PS";
            default: return "YUVA444";
        }
    }
    if (sub_w == 1 && sub_h == 0) {
        if (!alpha) {
            switch (bits) {
                case 8: return "YV16";
                case 10: return "YUV422P10";
                case 12: return "YUV422P12";
                case 14: return "YUV422P14";
                case 16: return "YUV422P16";
                case 32: return "YUV422PS";
                default: return "YUV422";
            }
        }
        switch (bits) {
            case 8: return "YUVA422";
            case 10: return "YUVA422P10";
            case 12: return "YUVA422P12";
            case 14: return "YUVA422P14";
            case 16: return "YUVA422P16";
            case 32: return "YUVA422PS";
            default: return "YUVA422";
        }
    }
    if (sub_w == 1 && sub_h == 1) {
        if (!alpha) {
            switch (bits) {
                case 8: return "YV12";
                case 10: return "YUV420P10";
                case 12: return "YUV420P12";
                case 14: return "YUV420P14";
                case 16: return "YUV420P16";
                case 32: return "YUV420PS";
                default: return "YUV420";
            }
        }
        switch (bits) {
            case 8: return "YUVA420";
            case 10: return "YUVA420P10";
            case 12: return "YUVA420P12";
            case 14: return "YUVA420P14";
            case 16: return "YUVA420P16";
            case 32: return "YUVA420PS";
            default: return "YUVA420";
        }
    }
    if (sub_w == 0 && sub_h == 1) {
        if (!alpha) {
            switch (bits) {
                case 8: return "YUV440";
                case 10: return "YUV440P10";
                case 12: return "YUV440P12";
                case 14: return "YUV440P14";
                case 16: return "YUV440P16";
                case 32: return "YUV440PS";
                default: return "YUV440";
            }
        }
        switch (bits) {
            case 8: return "YUVA440";
            case 10: return "YUVA440P10";
            case 12: return "YUVA440P12";
            case 14: return "YUVA440P14";
            case 16: return "YUVA440P16";
            case 32: return "YUVA440PS";
            default: return "YUVA440";
        }
    }
    if (sub_w == 2 && sub_h == 0) {
        if (!alpha) {
            switch (bits) {
                case 8: return "YV411";
                case 10: return "YUV411P10";
                case 12: return "YUV411P12";
                case 14: return "YUV411P14";
                case 16: return "YUV411P16";
                case 32: return "YUV411PS";
                default: return "YUV411";
            }
        }
        switch (bits) {
            case 8: return "YUVA411";
            case 10: return "YUVA411P10";
            case 12: return "YUVA411P12";
            case 14: return "YUVA411P14";
            case 16: return "YUVA411P16";
            case 32: return "YUVA411PS";
            default: return "YUVA411";
        }
    }
    if (sub_w == 2 && sub_h == 2) {
        if (!alpha) {
            switch (bits) {
                case 8: return "YUV410";
                case 10: return "YUV410P10";
                case 12: return "YUV410P12";
                case 14: return "YUV410P14";
                case 16: return "YUV410P16";
                case 32: return "YUV410PS";
                default: return "YUV410";
            }
        }
        switch (bits) {
            case 8: return "YUVA410";
            case 10: return "YUVA410P10";
            case 12: return "YUVA410P12";
            case 14: return "YUVA410P14";
            case 16: return "YUVA410P16";
            case 32: return "YUVA410PS";
            default: return "YUVA410";
        }
    }
    return "YUV";
}

constexpr std::string_view greyFormatName(bool alpha, std::uint8_t bits) noexcept {
    if (!alpha) {
        switch (bits) {
            case 8: return "Y8";
            case 10: return "Y10";
            case 12: return "Y12";
            case 14: return "Y14";
            case 16: return "Y16";
            case 32: return "Y32";
            default: return "Y";
        }
    }
    switch (bits) {
        case 8: return "YA8";
        case 10: return "YA10";
        case 12: return "YA12";
        case 14: return "YA14";
        case 16: return "YA16";
        case 32: return "YAS";
        default: return "YA";
    }
}

constexpr std::string_view planarRgbFormatName(bool alpha, std::uint8_t bits) noexcept {
    if (!alpha) {
        switch (bits) {
            case 8: return "RGBP";
            case 10: return "RGBP10";
            case 12: return "RGBP12";
            case 14: return "RGBP14";
            case 16: return "RGBP16";
            case 32: return "RGBPS";
            default: return "RGBP";
        }
    }
    switch (bits) {
        case 8: return "RGBAP";
        case 10: return "RGBAP10";
        case 12: return "RGBAP12";
        case 14: return "RGBAP14";
        case 16: return "RGBAP16";
        case 32: return "RGBAPS";
        default: return "RGBAP";
    }
}

}  // namespace

PixelFormatInfo describePixelFormat(int avs_pixel_type) noexcept {
    PixelFormatInfo info;
    info.avs_pixel_type = avs_pixel_type;

    if (avs_pixel_type == AVS_CS_UNKNOWN) {
        return info;
    }

    const std::uint8_t bits = extractBitsPerComponent(avs_pixel_type);
    const std::uint8_t bytes = bytesForBits(bits);
    if (bits == 0 || bytes == 0) {
        return info;
    }

    info.bits_per_component = bits;
    info.bytes_per_component = bytes;
    info.sample_format = (bits == 32) ? SampleFormat::Float : SampleFormat::UnsignedInt;

    // Interleaved / packed formats
    if ((avs_pixel_type & AVS_CS_PLANAR) == 0) {
        info.is_packed = true;
        info.num_planes = 1;
        info.avs_plane_ids = {AVS_DEFAULT_PLANE, 0, 0, 0};

        if (avs_pixel_type == AVS_CS_YUY2) {
            info.name = "YUY2";
            info.family = ColorFamily::Yuv;
            info.num_components = 3;
            info.subsampling_w_log2 = 1;
            info.subsampling_h_log2 = 0;
            info.is_yuy2 = true;
            return info;
        }
        if (avs_pixel_type == AVS_CS_BGR24 || avs_pixel_type == AVS_CS_BGR48) {
            info.name = (bits == 8) ? "RGB24" : "RGB48";
            info.family = ColorFamily::Rgb;
            info.num_components = 3;
            info.is_bottom_up = true;
            return info;
        }
        if (avs_pixel_type == AVS_CS_BGR32 || avs_pixel_type == AVS_CS_BGR64) {
            info.name = (bits == 8) ? "RGB32" : "RGB64";
            info.family = ColorFamily::Rgb;
            info.num_components = 4;
            info.has_alpha = true;
            info.is_bottom_up = true;
            return info;
        }
        return PixelFormatInfo{.avs_pixel_type = avs_pixel_type};
    }

    // Planar formats
    info.is_planar = true;
    const int base = avs_pixel_type & AVS_CS_PLANAR_FILTER & ~AVS_CS_SAMPLE_BITS_MASK;

    // Greyscale (Y) and Greyscale + Alpha (YA)
    if (base == (AVS_CS_GENERIC_Y & AVS_CS_PLANAR_FILTER)) {
        info.name = greyFormatName(false, bits);
        info.family = ColorFamily::Grey;
        info.num_components = 1;
        info.num_planes = 1;
        info.avs_plane_ids = {AVS_PLANAR_Y, 0, 0, 0};
        return info;
    }
    if (base == (AVS_CS_GENERIC_YA & AVS_CS_PLANAR_FILTER)) {
        info.name = greyFormatName(true, bits);
        info.family = ColorFamily::Grey;
        info.num_components = 2;
        info.num_planes = 2;
        info.has_alpha = true;
        info.avs_plane_ids = {AVS_PLANAR_Y, AVS_PLANAR_A, 0, 0};
        return info;
    }

    // Planar RGB / RGBA (canonical logical plane order: R, G, B [, A])
    if (base == (AVS_CS_GENERIC_RGBP & AVS_CS_PLANAR_FILTER)) {
        info.name = planarRgbFormatName(false, bits);
        info.family = ColorFamily::Rgb;
        info.num_components = 3;
        info.num_planes = 3;
        info.avs_plane_ids = {AVS_PLANAR_R, AVS_PLANAR_G, AVS_PLANAR_B, 0};
        return info;
    }
    if (base == (AVS_CS_GENERIC_RGBAP & AVS_CS_PLANAR_FILTER)) {
        info.name = planarRgbFormatName(true, bits);
        info.family = ColorFamily::Rgb;
        info.num_components = 4;
        info.num_planes = 4;
        info.has_alpha = true;
        info.avs_plane_ids = {AVS_PLANAR_R, AVS_PLANAR_G, AVS_PLANAR_B, AVS_PLANAR_A};
        return info;
    }

    // Planar YUV / YUVA
    const bool is_yuv = (avs_pixel_type & AVS_CS_YUV) != 0;
    const bool is_yuva = (avs_pixel_type & AVS_CS_YUVA) != 0;
    if (is_yuv || is_yuva) {
        int sub_w = 0;
        switch (avs_pixel_type & AVS_CS_SUB_WIDTH_MASK) {
            case AVS_CS_SUB_WIDTH_1: sub_w = 0; break;
            case AVS_CS_SUB_WIDTH_2: sub_w = 1; break;
            case AVS_CS_SUB_WIDTH_4: sub_w = 2; break;
            default: return PixelFormatInfo{.avs_pixel_type = avs_pixel_type};
        }

        int sub_h = 0;
        switch (avs_pixel_type & AVS_CS_SUB_HEIGHT_MASK) {
            case AVS_CS_SUB_HEIGHT_1: sub_h = 0; break;
            case AVS_CS_SUB_HEIGHT_2: sub_h = 1; break;
            case AVS_CS_SUB_HEIGHT_4: sub_h = 2; break;
            default: return PixelFormatInfo{.avs_pixel_type = avs_pixel_type};
        }

        const bool is_i420 = (avs_pixel_type == AVS_CS_I420);
        info.name = yuvFormatName(sub_w, sub_h, is_yuva, bits, is_i420);
        info.family = ColorFamily::Yuv;
        info.subsampling_w_log2 = static_cast<std::uint8_t>(sub_w);
        info.subsampling_h_log2 = static_cast<std::uint8_t>(sub_h);
        info.has_alpha = is_yuva;
        info.num_components = is_yuva ? 4 : 3;
        info.num_planes = is_yuva ? 4 : 3;
        info.avs_plane_ids = {AVS_PLANAR_Y, AVS_PLANAR_U, AVS_PLANAR_V,
                              is_yuva ? AVS_PLANAR_A : 0};
        return info;
    }

    return PixelFormatInfo{.avs_pixel_type = avs_pixel_type};
}

std::string_view audioSampleTypeName(int avs_sample_type) noexcept {
    switch (avs_sample_type) {
        case AVS_SAMPLE_INT8: return "Int8";
        case AVS_SAMPLE_INT16: return "Int16";
        case AVS_SAMPLE_INT24: return "Int24";
        case AVS_SAMPLE_INT32: return "Int32";
        case AVS_SAMPLE_FLOAT: return "Float32";
        default: return "Unknown";
    }
}

int audioSampleByteSize(int avs_sample_type) noexcept {
    switch (avs_sample_type) {
        case AVS_SAMPLE_INT8: return 1;
        case AVS_SAMPLE_INT16: return 2;
        case AVS_SAMPLE_INT24: return 3;
        case AVS_SAMPLE_INT32: return 4;
        case AVS_SAMPLE_FLOAT: return 4;
        default: return 0;
    }
}

}  // namespace avsprism::avs
