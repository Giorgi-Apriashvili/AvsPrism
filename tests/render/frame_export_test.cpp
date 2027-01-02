#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "avs/AvsLibrary.h"
#include "render/FrameExport.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

#ifdef _WIN32
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

using namespace avsprism;
using namespace avsprism::render;

namespace {

std::vector<std::uint8_t> readPrefix(const std::filesystem::path& p, std::size_t n) {
    std::ifstream in(p, std::ios::binary);
    std::vector<std::uint8_t> buf(n, 0);
    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(n));
    buf.resize(static_cast<std::size_t>(in.gcount()));
    return buf;
}

#ifdef _WIN32
struct DecodedWicImage {
    UINT width = 0;
    UINT height = 0;
    WICPixelFormatGUID native_format{};
    std::vector<std::uint16_t> rgb16;  // 3 channels per pixel (R, G, B)
    std::vector<std::uint8_t> rgb8;    // 3 channels per pixel (R, G, B)
};

DecodedWicImage decodeWicImage(const std::filesystem::path& p) {
    const bool did_init = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    struct Guard {
        bool active = false;
        ~Guard() {
            if (active) CoUninitialize();
        }
    } g{did_init};

    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    REQUIRE(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&factory))));
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    REQUIRE(SUCCEEDED(factory->CreateDecoderFromFilename(
        p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)));
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    REQUIRE(SUCCEEDED(decoder->GetFrame(0, &frame)));

    DecodedWicImage out;
    REQUIRE(SUCCEEDED(frame->GetSize(&out.width, &out.height)));
    REQUIRE(SUCCEEDED(frame->GetPixelFormat(&out.native_format)));

    if (IsEqualGUID(out.native_format, GUID_WICPixelFormat48bppRGB)) {
        out.rgb16.resize(static_cast<std::size_t>(out.width) * out.height * 3U);
        REQUIRE(SUCCEEDED(frame->CopyPixels(
            nullptr, out.width * 6U,
            static_cast<UINT>(out.rgb16.size() * sizeof(std::uint16_t)),
            reinterpret_cast<BYTE*>(out.rgb16.data()))));
    } else if (IsEqualGUID(out.native_format, GUID_WICPixelFormat24bppBGR)) {
        std::vector<std::uint8_t> bgr(static_cast<std::size_t>(out.width) * out.height * 3U);
        REQUIRE(SUCCEEDED(frame->CopyPixels(nullptr, out.width * 3U,
                                            static_cast<UINT>(bgr.size()), bgr.data())));
        out.rgb8.resize(bgr.size());
        for (std::size_t i = 0; i < static_cast<std::size_t>(out.width) * out.height; ++i) {
            out.rgb8[i * 3U + 0U] = bgr[i * 3U + 2U];
            out.rgb8[i * 3U + 1U] = bgr[i * 3U + 1U];
            out.rgb8[i * 3U + 2U] = bgr[i * 3U + 0U];
        }
    }
    return out;
}
#endif

}  // namespace

TEST_CASE("WIC FrameExport writes valid 8-bit and 16-bit RGB PNG, BMP, and TIFF snapshots",
          "[render][export]") {
    auto lib = avs::AvsLibrary::load();
    if (!lib.has_value()) {
        SKIP("AviSynth+ runtime not present");
    }
    auto env = avs::AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    auto eval = (*env)->evalScript(
        "ColorBarsHD(width=160, height=90)\n"
        "ConvertToYUV420(matrix=\"Rec709\")\n"
        "ConvertBits(10)\n");
    REQUIRE(eval.has_value());
    auto frame = eval->clip->getFrame(0);
    REQUIRE(frame.has_value());

    auto dev = D3D11Device::create(/*prefer_warp=*/true);
    REQUIRE(dev.has_value());

    const auto tmp_dir = std::filesystem::temp_directory_path() / "avsprism_export_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir);

    const auto png8_path = tmp_dir / "snapshot_8bit.png";
    const auto png16_path = tmp_dir / "snapshot_16bit.png";
    const auto bmp_path = tmp_dir / "snapshot.bmp";
    const auto tif8_path = tmp_dir / "snapshot_8bit.tiff";
    const auto tif16_path = tmp_dir / "snapshot_16bit.tiff";

    REQUIRE(exportFrameToFile(*dev, **frame, png8_path, {}, ImageExportFormat::AutoFromExtension,
                              ImageBitDepth::Bit8)
                .has_value());
    REQUIRE(exportFrameToFile(*dev, **frame, png16_path, {}, ImageExportFormat::AutoFromExtension,
                              ImageBitDepth::Bit16)
                .has_value());
    REQUIRE(exportFrameToFile(*dev, **frame, bmp_path, {}, ImageExportFormat::AutoFromExtension,
                              ImageBitDepth::Bit16)  // BMP gracefully downconverts to 8-bit
                .has_value());
    REQUIRE(exportFrameToFile(*dev, **frame, tif8_path, {}, ImageExportFormat::AutoFromExtension,
                              ImageBitDepth::Bit8)
                .has_value());
    REQUIRE(exportFrameToFile(*dev, **frame, tif16_path, {}, ImageExportFormat::AutoFromExtension,
                              ImageBitDepth::Bit16)
                .has_value());

    // Verify PNG signature + IHDR bit depth (byte 24) and color type 2 = Truecolor RGB (byte 25)
    const auto png8_hdr = readPrefix(png8_path, 26);
    REQUIRE(png8_hdr.size() == 26);
    REQUIRE(png8_hdr[0] == 0x89);
    REQUIRE(png8_hdr[1] == 'P');
    REQUIRE(png8_hdr[12] == 'I');
    REQUIRE(png8_hdr[15] == 'R');
    REQUIRE(png8_hdr[24] == 8);
    REQUIRE(png8_hdr[25] == 2);

    const auto png16_hdr = readPrefix(png16_path, 26);
    REQUIRE(png16_hdr.size() == 26);
    REQUIRE(png16_hdr[0] == 0x89);
    REQUIRE(png16_hdr[1] == 'P');
    REQUIRE(png16_hdr[24] == 16);
    REQUIRE(png16_hdr[25] == 2);

    const auto bmp_hdr = readPrefix(bmp_path, 2);
    REQUIRE(bmp_hdr.size() == 2);
    REQUIRE(bmp_hdr[0] == 'B');
    REQUIRE(bmp_hdr[1] == 'M');

    const auto tif16_hdr = readPrefix(tif16_path, 4);
    REQUIRE(tif16_hdr.size() == 4);
    REQUIRE(((tif16_hdr[0] == 'I' && tif16_hdr[1] == 'I' && tif16_hdr[2] == 42) ||
             (tif16_hdr[0] == 'M' && tif16_hdr[1] == 'M' && tif16_hdr[3] == 42)));

#ifdef _WIN32
    // Verify true RGB channel ordering (no R<->B swap) on 16-bit PNG & TIFF
    auto rgb_eval = (*env)->evalScript(
        "r = BlankClip(length=2, width=8, height=8, pixel_type=\"RGB32\", color=$FF0000)\n"
        "g = BlankClip(length=2, width=8, height=8, pixel_type=\"RGB32\", color=$00FF00)\n"
        "b = BlankClip(length=2, width=8, height=8, pixel_type=\"RGB32\", color=$0000FF)\n"
        "StackHorizontal(r, g, b).ConvertBits(16)\n");
    REQUIRE(rgb_eval.has_value());
    auto rgb_frame = rgb_eval->clip->getFrame(0);
    REQUIRE(rgb_frame.has_value());

    const auto rgb_png16 = tmp_dir / "rgb_bars_16.png";
    const auto rgb_tif16 = tmp_dir / "rgb_bars_16.tiff";
    REQUIRE(exportFrameToFile(*dev, **rgb_frame, rgb_png16, {}, ImageExportFormat::Png,
                              ImageBitDepth::Bit16)
                .has_value());
    REQUIRE(exportFrameToFile(*dev, **rgb_frame, rgb_tif16, {}, ImageExportFormat::Tiff,
                              ImageBitDepth::Bit16)
                .has_value());

    for (const auto& p : {rgb_png16, rgb_tif16}) {
        const auto dec = decodeWicImage(p);
        REQUIRE(dec.width == 24);
        REQUIRE(dec.height == 8);
        REQUIRE(IsEqualGUID(dec.native_format, GUID_WICPixelFormat48bppRGB));
        auto at = [&](UINT x, UINT y, UINT ch) {
            return dec.rgb16[(static_cast<std::size_t>(y) * dec.width + x) * 3U + ch];
        };
        REQUIRE(at(4, 4, 0) > 64000);
        REQUIRE(at(4, 4, 1) < 512);
        REQUIRE(at(4, 4, 2) < 512);
        REQUIRE(at(12, 4, 1) > 64000);
        REQUIRE(at(12, 4, 0) < 512);
        REQUIRE(at(12, 4, 2) < 512);
        REQUIRE(at(20, 4, 2) > 64000);
        REQUIRE(at(20, 4, 0) < 512);
        REQUIRE(at(20, 4, 1) < 512);
    }

    // Sub-8-bit precision proof: adjacent 10-bit code values 512 vs 513 collapse in 8-bit PNG
    // (both round to 128) but remain cleanly distinct in both 16-bit PNG and 16-bit TIFF!
    auto prec_eval = (*env)->evalScript(
        "BlankClip(length=2, width=16, height=8, pixel_type=\"YUV444P10\")\n"
        "Expr(\"sx 8 < 512 513 ?\", \"512\", \"512\")\n"
        "propSet(\"_ColorRange\", 0)\n");
    REQUIRE(prec_eval.has_value());
    auto prec_frame = prec_eval->clip->getFrame(0);
    REQUIRE(prec_frame.has_value());

    const auto prec_png8 = tmp_dir / "prec_8.png";
    const auto prec_png16 = tmp_dir / "prec_16.png";
    const auto prec_tif16 = tmp_dir / "prec_16.tiff";
    REQUIRE(exportFrameToFile(*dev, **prec_frame, prec_png8, {}, ImageExportFormat::Png,
                              ImageBitDepth::Bit8)
                .has_value());
    REQUIRE(exportFrameToFile(*dev, **prec_frame, prec_png16, {}, ImageExportFormat::Png,
                              ImageBitDepth::Bit16)
                .has_value());
    REQUIRE(exportFrameToFile(*dev, **prec_frame, prec_tif16, {}, ImageExportFormat::Tiff,
                              ImageBitDepth::Bit16)
                .has_value());

    const auto dec8 = decodeWicImage(prec_png8);
    REQUIRE(IsEqualGUID(dec8.native_format, GUID_WICPixelFormat24bppBGR));
    const std::uint8_t left8 = dec8.rgb8[(4U * 16U + 4U) * 3U];
    const std::uint8_t right8 = dec8.rgb8[(4U * 16U + 12U) * 3U];
    REQUIRE(left8 == right8);

    for (const auto& p : {prec_png16, prec_tif16}) {
        const auto dec16 = decodeWicImage(p);
        REQUIRE(IsEqualGUID(dec16.native_format, GUID_WICPixelFormat48bppRGB));
        const std::uint16_t left16 = dec16.rgb16[(4U * 16U + 4U) * 3U];
        const std::uint16_t right16 = dec16.rgb16[(4U * 16U + 12U) * 3U];
        REQUIRE(right16 > left16);
        REQUIRE(static_cast<int>(right16) - static_cast<int>(left16) >= 50);
    }

    // Translucent 16-bit RGBA buffer encodes cleanly as 64bppRGBA
    const std::vector<std::uint16_t> rgba16_alpha = {
        65535, 1000, 2000, 32768, 1000, 65535, 2000, 65535,
    };
    const auto alpha_png16 = tmp_dir / "alpha_16.png";
    REQUIRE(exportRgba16ToFile(rgba16_alpha, 2, 1, alpha_png16, ImageExportFormat::Png).has_value());
    const auto dec_alpha = decodeWicImage(alpha_png16);
    REQUIRE(IsEqualGUID(dec_alpha.native_format, GUID_WICPixelFormat64bppRGBA));
#endif

    // Validation error guards & atomic temp-file cleanup
    REQUIRE_FALSE(std::filesystem::exists(png16_path.wstring() + L".part"));
    const auto bad_out = tmp_dir / "nonexistent_subdir" / "fail.png";
    REQUIRE_FALSE(exportRgba16ToFile(rgba16_alpha, 2, 1, bad_out, ImageExportFormat::Png).has_value());
    REQUIRE_FALSE(std::filesystem::exists(bad_out.wstring() + L".part"));
    REQUIRE_FALSE(exportRgba16ToFile({}, 0, 10, png16_path).has_value());
    REQUIRE_FALSE(exportRgba16ToFile({}, 4, 4, png16_path).has_value());
    REQUIRE(formatSupports16Bit(ImageExportFormat::Png));
    REQUIRE(formatSupports16Bit(ImageExportFormat::Tiff));
    REQUIRE_FALSE(formatSupports16Bit(ImageExportFormat::Bmp));
    REQUIRE_FALSE(formatSupports16Bit(ImageExportFormat::Jpeg));

    std::filesystem::remove_all(tmp_dir, ec);
}
