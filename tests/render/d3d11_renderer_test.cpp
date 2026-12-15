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

TEST_CASE("D3D11 crop overlay tints cropped pixels cleanly with 1-screen-pixel hairline at 1x and 1600% zoom",
          "[render][d3d11][gpu][crop]") {
    auto dev = D3D11Device::create(/*prefer_warp=*/true);
    REQUIRE(dev.has_value());
    D3D11VideoRenderer renderer(*dev);
    REQUIRE(renderer.initializePipeline().has_value());

    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    // 128x96 RGB32 frame: black outer borders with green center ($20B040)
    auto clip = (*env)->evalClip(
        "BlankClip(length=1, width=88, height=56, pixel_type=\"RGB32\", color=$20B040)"
        ".AddBorders(20, 16, 20, 24, color=$000000)");
    REQUIRE(clip.has_value());
    auto fb = (*clip)->getFrame(0);
    REQUIRE(fb.has_value());
    REQUIRE(renderer.uploadPrimaryFrame(**fb).has_value());

    ViewportState st;
    st.fit_to_window = true;
    st.show_pixel_grid = false;
    st.crop_overlay = CropOverlayState{
        .enabled = true,
        .left = 20,
        .top = 16,
        .right = 20,
        .bottom = 24,
        .highlight_edge = CropEdge::Top,
    };
    renderer.setViewportState(st);

    auto rgba = renderer.renderOffscreenRgba8(128, 96);
    REQUIRE(rgba.has_value());

    // Cropped top black bar (y=4) must be inverted/tinted to bright cool icy-blue (NOT black)
    const auto top_bar = sampleRgba(*rgba, 128, 64, 4);
    CHECK(top_bar[0] > 180);
    CHECK(top_bar[1] > 210);
    CHECK(top_bar[2] > 235);

    // 1-screen-pixel cyan hairline sits on last cropped row (y=15); first active row (y=16) is untouched
    const auto top_hairline = sampleRgba(*rgba, 128, 64, 15);
    CHECK(top_hairline[0] < 90);
    CHECK(top_hairline[1] > 175);
    CHECK(top_hairline[2] > 230);

    const auto first_active = sampleRgba(*rgba, 128, 64, 16);
    CHECK(std::abs(first_active[0] - 0x20) <= 3);
    CHECK(std::abs(first_active[1] - 0xB0) <= 3);
    CHECK(std::abs(first_active[2] - 0x40) <= 3);

    // Bottom 1-screen-pixel cyan hairline sits on first cropped bottom row (y=72); y=71 is untouched
    const auto last_active = sampleRgba(*rgba, 128, 64, 71);
    CHECK(std::abs(last_active[0] - 0x20) <= 3);
    CHECK(std::abs(last_active[1] - 0xB0) <= 3);
    CHECK(std::abs(last_active[2] - 0x40) <= 3);

    const auto bot_hairline = sampleRgba(*rgba, 128, 64, 72);
    CHECK(bot_hairline[0] < 90);
    CHECK(bot_hairline[1] > 175);
    CHECK(bot_hairline[2] > 230);

    // At zoomed-out 1x framing (zoom < 4.0), active corner L-bracket sits strictly on the cropped
    // side of (left=20, top=16) without touching active pixel (20, 16).
    const auto tl_corner_bracket = sampleRgba(*rgba, 128, 19, 18);
    CHECK(tl_corner_bracket[0] < 90);
    CHECK(tl_corner_bracket[1] > 175);
    CHECK(tl_corner_bracket[2] > 230);
    const auto tl_active_pixel = sampleRgba(*rgba, 128, 20, 16);
    CHECK(std::abs(tl_active_pixel[0] - 0x20) <= 3);
    CHECK(std::abs(tl_active_pixel[1] - 0xB0) <= 3);
    CHECK(std::abs(tl_active_pixel[2] - 0x40) <= 3);

    // 1600% zoomed-in pixel inspection: 16x16 frame -> 256x256 viewport (16 screen px per source px)
    auto small_clip = (*env)->evalClip(
        "BlankClip(length=1, width=16, height=16, pixel_type=\"RGB32\", color=$B08050)");
    REQUIRE(small_clip.has_value());
    auto small_fb = (*small_clip)->getFrame(0);
    REQUIRE(small_fb.has_value());
    REQUIRE(renderer.uploadPrimaryFrame(**small_fb).has_value());

    ViewportState zst;
    zst.fit_to_window = false;
    zst.zoom = 16.0f;
    zst.show_pixel_grid = false;
    zst.crop_overlay = CropOverlayState{
        .enabled = true,
        .left = 0,
        .top = 4,
        .right = 0,
        .bottom = 0,
        .highlight_edge = CropEdge::Top,
    };
    renderer.setViewportState(zst);

    auto zoomed = renderer.renderOffscreenRgba8(256, 256);
    REQUIRE(zoomed.has_value());

    // Source row 3 spans screen y = 48..63. All interior screen pixels (e.g. y=56 and y=62) must
    // show the cool tinted cropped pixel (NOT a giant yellow bar!).
    const auto row3_mid = sampleRgba(*zoomed, 256, 128, 56);
    const auto row3_near_seam = sampleRgba(*zoomed, 256, 128, 62);
    CHECK(row3_mid[2] > row3_mid[0]);  // cool blue-tinted inversion of warm brown
    CHECK(std::abs(row3_mid[0] - row3_near_seam[0]) <= 2);
    CHECK(std::abs(row3_mid[1] - row3_near_seam[1]) <= 2);
    CHECK(std::abs(row3_mid[2] - row3_near_seam[2]) <= 2);

    // Only the single final screen pixel y=63 draws the 1px cyan seam hairline
    const auto seam_px = sampleRgba(*zoomed, 256, 128, 63);
    CHECK(seam_px[0] < 90);
    CHECK(seam_px[1] > 175);
    CHECK(seam_px[2] > 230);

    // Source row 4 starts at screen y=64 and is 100% untouched original warm brown ($B08050)
    const auto row4_first_screen_px = sampleRgba(*zoomed, 256, 128, 64);
    CHECK(std::abs(row4_first_screen_px[0] - 0xB0) <= 3);
    CHECK(std::abs(row4_first_screen_px[1] - 0x80) <= 3);
    CHECK(std::abs(row4_first_screen_px[2] - 0x50) <= 3);

    // Clamped coordinate mapping clamps pointer coordinates beyond image edges
    const auto outside_tl = renderer.screenToImageCoordClamped(-50.0, -30.0, 256, 256);
    REQUIRE(outside_tl.has_value());
    CHECK(outside_tl->first == 0.0);
    CHECK(outside_tl->second == 0.0);

    const auto outside_br = renderer.screenToImageCoordClamped(500.0, 500.0, 256, 256);
    REQUIRE(outside_br.has_value());
    CHECK(outside_br->first == 16.0);
    CHECK(outside_br->second == 16.0);
}

TEST_CASE("D3D11 Split-Wipe renders horizontal/vertical modes, A/B swap, and SDF drag handle",
          "[render][d3d11][gpu][compare]") {
    auto dev = D3D11Device::create(/*prefer_warp=*/true);
    REQUIRE(dev.has_value());
    D3D11VideoRenderer renderer(*dev);
    REQUIRE(renderer.initializePipeline().has_value());

    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    auto env = AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    auto clip_red = (*env)->evalClip(
        "BlankClip(length=1, width=200, height=120, pixel_type=\"RGB32\", color=$E02020)");
    auto clip_blue = (*env)->evalClip(
        "BlankClip(length=1, width=200, height=120, pixel_type=\"RGB32\", color=$2050E0)");
    REQUIRE(clip_red.has_value());
    REQUIRE(clip_blue.has_value());
    auto fb_red = (*clip_red)->getFrame(0);
    auto fb_blue = (*clip_blue)->getFrame(0);
    REQUIRE(fb_red.has_value());
    REQUIRE(fb_blue.has_value());
    REQUIRE(renderer.uploadPrimaryFrame(**fb_red).has_value());
    REQUIRE(renderer.uploadCompareFrame(**fb_blue).has_value());

    // 1. Vertical Split-Wipe at 50% with resting circular SDF grip knob at (100, 60)
    ViewportState st;
    st.compare_mode = CompareMode::SplitWipe;
    st.split_orientation = SplitOrientation::Vertical;
    st.split_pos = 0.5f;
    st.split_handle_pos = 0.5f;
    st.show_pixel_grid = false;
    renderer.setViewportState(st);

    auto vert_rest = renderer.renderOffscreenRgba8(200, 120);
    REQUIRE(vert_rest.has_value());
    // Left = red, Right = blue
    CHECK(sampleRgba(*vert_rest, 200, 30, 60)[0] > 210);
    CHECK(sampleRgba(*vert_rest, 200, 170, 60)[2] > 210);
    // Resting circular knob interior (100, 60) is dark frosted glass (distinct from red/blue)
    const auto knob_rest = sampleRgba(*vert_rest, 200, 100, 60);
    CHECK(knob_rest[0] < 60);
    CHECK(knob_rest[1] < 65);
    CHECK(knob_rest[2] < 80);
    // Resting right chevron leg near (105, 62) is bright white
    const auto chev_rest = sampleRgba(*vert_rest, 200, 105, 62);
    CHECK(chev_rest[0] > 180);
    CHECK(chev_rest[1] > 180);
    CHECK(chev_rest[2] > 190);

    // 2. Active dragging state fills the knob with vibrant accent cyan
    st.split_dragging = true;
    renderer.setViewportState(st);
    auto vert_drag = renderer.renderOffscreenRgba8(200, 120);
    REQUIRE(vert_drag.has_value());
    const auto knob_drag = sampleRgba(*vert_drag, 200, 100, 60);
    CHECK(knob_drag[0] < 90);
    CHECK(knob_drag[1] > 170);
    CHECK(knob_drag[2] > 230);

    // 3. Horizontal Split-Wipe with A/B swap: Top = B (blue), Bottom = A (red)
    st.split_orientation = SplitOrientation::Horizontal;
    st.split_pos = 0.5f;
    st.split_handle_pos = 0.5f;
    st.split_swap = true;
    st.split_dragging = false;
    st.split_hovered = true;
    renderer.setViewportState(st);

    auto horiz_swap = renderer.renderOffscreenRgba8(200, 120);
    REQUIRE(horiz_swap.has_value());
    CHECK(sampleRgba(*horiz_swap, 200, 40, 20)[2] > 210);   // Top = swapped B (blue)
    CHECK(sampleRgba(*horiz_swap, 200, 40, 100)[0] > 210);  // Bottom = swapped A (red)
    // Hovered horizontal divider line at (40, 60) lights up bright cyan
    const auto hline = sampleRgba(*horiz_swap, 200, 40, 60);
    CHECK(hline[1] > 175);
    CHECK(hline[2] > 220);

    // 4. Side-by-Side also respects split_swap (Left = B blue, Right = A red)
    st.compare_mode = CompareMode::SideBySide;
    st.split_swap = true;
    renderer.setViewportState(st);
    auto sbs_swap = renderer.renderOffscreenRgba8(200, 120);
    REQUIRE(sbs_swap.has_value());
    CHECK(sampleRgba(*sbs_swap, 200, 40, 60)[2] > 210);
    CHECK(sampleRgba(*sbs_swap, 200, 160, 60)[0] > 210);
}
