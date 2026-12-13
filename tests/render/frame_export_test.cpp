#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "avs/AvsLibrary.h"
#include "render/FrameExport.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <vector>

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

}  // namespace

TEST_CASE("WIC FrameExport writes valid PNG, BMP, and TIFF snapshots from 10-bit AviSynth+ frames",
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
    std::filesystem::create_directories(tmp_dir);

    const auto png_path = tmp_dir / "snapshot.png";
    const auto bmp_path = tmp_dir / "snapshot.bmp";
    const auto tif_path = tmp_dir / "snapshot.tiff";

    REQUIRE(exportFrameToFile(*dev, **frame, png_path).has_value());
    REQUIRE(exportFrameToFile(*dev, **frame, bmp_path).has_value());
    REQUIRE(exportFrameToFile(*dev, **frame, tif_path).has_value());

    // Verify PNG signature: 89 50 4E 47 0D 0A 1A 0A
    const auto png_hdr = readPrefix(png_path, 8);
    REQUIRE(png_hdr.size() == 8);
    REQUIRE(png_hdr[0] == 0x89);
    REQUIRE(png_hdr[1] == 'P');
    REQUIRE(png_hdr[2] == 'N');
    REQUIRE(png_hdr[3] == 'G');

    // Verify BMP signature: 'B' 'M'
    const auto bmp_hdr = readPrefix(bmp_path, 2);
    REQUIRE(bmp_hdr.size() == 2);
    REQUIRE(bmp_hdr[0] == 'B');
    REQUIRE(bmp_hdr[1] == 'M');

    // Verify TIFF signature: 'I''I' 42 00 or 'M''M' 00 42
    const auto tif_hdr = readPrefix(tif_path, 4);
    REQUIRE(tif_hdr.size() == 4);
    REQUIRE(((tif_hdr[0] == 'I' && tif_hdr[1] == 'I' && tif_hdr[2] == 42) ||
             (tif_hdr[0] == 'M' && tif_hdr[1] == 'M' && tif_hdr[3] == 42)));

    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
}
