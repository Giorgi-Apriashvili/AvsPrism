#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "render/D3D11VideoRenderer.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

using namespace avsprism::avs;
using namespace avsprism::render;

namespace {

std::array<int, 4> sampleRgba(const std::vector<std::uint8_t>& img, int width, int x, int y) {
    const std::size_t off = (static_cast<std::size_t>(y) * width + x) * 4;
    return {img[off + 0], img[off + 1], img[off + 2], img[off + 3]};
}

}  // namespace

TEST_CASE("D3D11 WARP shader renders all AviSynth+ RGB/YUV/HBD/32f/YUY2 formats accurately",
          "[render][d3d11][gpu]") {
    auto dev = D3D11Device::create(/*prefer_warp=*/true);
    REQUIRE(dev.has_value());
    REQUIRE((*dev)->isWarp());

    D3D11VideoRenderer renderer(*dev);
    REQUIRE(renderer.initializePipeline().has_value());

    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    // Reference orange-teal color: R=224 (0xE0), G=128 (0x80), B=32 (0x20)
    struct Case {
        const char* label;
        const char* script;
    };
    const Case cases[] = {
        {"RGB24", "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB24\", color=$E08020)"},
        {"RGB32", "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB32\", color=$E08020)"},
        {"RGB64",
         "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB32\", color=$E08020).ConvertToRGB64()"},
        {"RGBP16",
         "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB32\", color=$E08020).ConvertToPlanarRGB().ConvertBits(16)"},
        {"YV12_Rec709",
         "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB32\", color=$E08020).ConvertToYUV420(matrix=\"Rec709\").propSet(\"_Matrix\", 1).propSet(\"_ColorRange\", 1)"},
        {"YUV420P10_Rec709",
         "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB32\", color=$E08020).ConvertToYUV420(matrix=\"Rec709\").ConvertBits(10).propSet(\"_Matrix\", 1).propSet(\"_ColorRange\", 1)"},
        {"YUV420PS_32f_Rec709",
         "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB32\", color=$E08020).ConvertToYUV420(matrix=\"Rec709\").ConvertBits(32).propSet(\"_Matrix\", 1).propSet(\"_ColorRange\", 1)"},
        {"YUY2_Rec709",
         "BlankClip(length=2, width=64, height=32, pixel_type=\"RGB32\", color=$E08020).ConvertToYUY2(matrix=\"Rec709\").propSet(\"_Matrix\", 1).propSet(\"_ColorRange\", 1)"},
    };

    for (const auto& c : cases) {
        INFO("GPU rendering format: " << c.label);
        auto clip = (*env)->evalClip(c.script);
        REQUIRE(clip.has_value());
        auto fb = (*clip)->getFrame(0);
        REQUIRE(fb.has_value());

        ViewportState st;
        st.fit_to_window = true;
        st.show_pixel_grid = false;
        renderer.setViewportState(st);

        REQUIRE(renderer.uploadPrimaryFrame(**fb).has_value());
        auto rgba = renderer.renderOffscreenRgba8(64, 32);
        REQUIRE(rgba.has_value());

        const auto px = sampleRgba(*rgba, 64, 32, 16);
        REQUIRE(std::abs(px[0] - 224) <= 4);
        REQUIRE(std::abs(px[1] - 128) <= 4);
        REQUIRE(std::abs(px[2] - 32) <= 4);
    }
}

TEST_CASE("D3D11 Split-Wipe, Difference Heatmap, and coordinate mapping work on GPU",
          "[render][d3d11][gpu]") {
    auto dev = D3D11Device::create(/*prefer_warp=*/true);
    REQUIRE(dev.has_value());
    D3D11VideoRenderer renderer(*dev);

    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    auto clip_red =
        (*env)->evalClip("BlankClip(length=1, width=64, height=32, pixel_type=\"RGB32\", color=$FF0000)");
    auto clip_blue =
        (*env)->evalClip("BlankClip(length=1, width=64, height=32, pixel_type=\"RGB32\", color=$0000FF)");
    REQUIRE(clip_red.has_value());
    REQUIRE(clip_blue.has_value());

    auto fb_red = (*clip_red)->getFrame(0);
    auto fb_blue = (*clip_blue)->getFrame(0);
    REQUIRE(fb_red.has_value());
    REQUIRE(fb_blue.has_value());

    REQUIRE(renderer.uploadPrimaryFrame(**fb_red).has_value());
    REQUIRE(renderer.uploadCompareFrame(**fb_blue).has_value());

    // Split-Wipe at 50%: left = red, right = blue
    ViewportState st;
    st.compare_mode = CompareMode::SplitWipe;
    st.split_pos = 0.5f;
    st.show_pixel_grid = false;
    renderer.setViewportState(st);

    auto wipe = renderer.renderOffscreenRgba8(64, 32);
    REQUIRE(wipe.has_value());
    const auto left_px = sampleRgba(*wipe, 64, 12, 16);
    const auto right_px = sampleRgba(*wipe, 64, 52, 16);
    REQUIRE(left_px[0] > 240);
    REQUIRE(left_px[2] < 10);
    REQUIRE(right_px[2] > 240);
    REQUIRE(right_px[0] < 10);

    // Difference Heatmap: red vs blue saturates bright hot red
    st.compare_mode = CompareMode::DiffHeatmap;
    renderer.setViewportState(st);
    auto diff_hot = renderer.renderOffscreenRgba8(64, 32);
    REQUIRE(diff_hot.has_value());
    REQUIRE(sampleRgba(*diff_hot, 64, 32, 16)[0] > 220);

    // Coordinate mapping at 1:1 fit
    const auto mapped = renderer.screenToImagePixel(32.0, 16.0, 64, 32);
    REQUIRE(mapped.has_value());
    REQUIRE(mapped->first == 32);
    REQUIRE(mapped->second == 16);

    // Horizontal & vertical flip mirrors screen-to-image coordinate mapping
    st.compare_mode = CompareMode::Single;
    st.flip_horizontal = true;
    st.flip_vertical = true;
    renderer.setViewportState(st);
    const auto flipped = renderer.screenToImagePixel(4.5, 2.5, 64, 32);
    REQUIRE(flipped.has_value());
    REQUIRE(flipped->first == 59);
    REQUIRE(flipped->second == 29);

    // Clearing the primary frame resets GPU output to dark clear color instead of stale frame
    renderer.clearPrimaryFrame();
    auto cleared = renderer.renderOffscreenRgba8(64, 32);
    REQUIRE(cleared.has_value());
    const auto bg_px = sampleRgba(*cleared, 64, 32, 16);
    REQUIRE(bg_px[0] < 35);
    REQUIRE(bg_px[1] < 35);
    REQUIRE(bg_px[2] < 40);
    REQUIRE(!renderer.screenToImagePixel(32.0, 16.0, 64, 32).has_value());
}
