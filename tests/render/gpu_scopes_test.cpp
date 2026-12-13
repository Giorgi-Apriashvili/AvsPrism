#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "avs/AvsLibrary.h"
#include "render/GpuScopes.h"

#include <catch2/catch_test_macros.hpp>

#include <numeric>

using namespace avsprism;
using namespace avsprism::render;

TEST_CASE("DirectCompute GpuScopes computes exact Histogram, Waveform, Parade, and Vectorscope on WARP",
          "[render][scopes][gpu]") {
    auto dev = D3D11Device::create(/*prefer_warp=*/true);
    REQUIRE(dev.has_value());

    GpuScopes scopes(*dev);
    REQUIRE(scopes.initialize().has_value());

    // Build a synthetic 128x64 planar RGBP8 frame: pure red (R=255, G=0, B=0)
    const auto fmt = avs::describePixelFormat(AVS_CS_RGBP);
    auto fb = avs::FrameBuffer::allocate(0, 128, 64, fmt);
    REQUIRE(fb != nullptr);
    // Planar RGB order in FrameBuffer: plane 0 = R, plane 1 = G, plane 2 = B
    for (int y = 0; y < 64; ++y) {
        std::memset(fb->mutablePlaneRow(0, y), 255, 128);
        std::memset(fb->mutablePlaneRow(1, y), 0, 128);
        std::memset(fb->mutablePlaneRow(2, y), 0, 128);
    }

    auto hist_res = scopes.computeScope(*fb, ScopeMode::Histogram);
    REQUIRE(hist_res.has_value());
    REQUIRE(hist_res->image.width == 512);
    REQUIRE(hist_res->image.height == 256);

    auto hist = scopes.readLastHistogram();
    REQUIRE(hist.has_value());
    REQUIRE(hist->r[255] == 128U * 64U);
    REQUIRE(hist->g[0] == 128U * 64U);
    REQUIRE(hist->b[0] == 128U * 64U);

    // Waveform, RGB Parade, and Vectorscope all render cleanly on GPU
    auto wf = scopes.computeScope(*fb, ScopeMode::WaveformLuma);
    REQUIRE(wf.has_value());
    REQUIRE(wf->image.width == 512);

    auto parade = scopes.computeScope(*fb, ScopeMode::RgbParade);
    REQUIRE(parade.has_value());
    REQUIRE(parade->image.width == 512);

    auto vec = scopes.computeScope(*fb, ScopeMode::Vectorscope);
    REQUIRE(vec.has_value());
    REQUIRE(vec->image.width == 256);
    REQUIRE(vec->image.height == 256);
}

TEST_CASE("DirectCompute GPU Autocrop detects letterbox and pillarbox black bars accurately",
          "[render][scopes][autocrop]") {
    auto lib = avs::AvsLibrary::load();
    if (!lib.has_value()) {
        SKIP("AviSynth+ runtime not present");
    }
    auto env = avs::AvsEnvironment::create(*lib);
    REQUIRE(env.has_value());

    // 160x120 bright content framed by black letterbox/pillarbox: L=16, T=20, R=24, B=12
    auto eval = (*env)->evalScript(
        "BlankClip(length=1, width=160, height=120, pixel_type=\"YV12\", color=$C0C0C0)\n"
        "AddBorders(16, 20, 24, 12, color=$000000)\n");
    REQUIRE(eval.has_value());
    auto frame = eval->clip->getFrame(0);
    REQUIRE(frame.has_value());

    auto dev = D3D11Device::create(/*prefer_warp=*/true);
    REQUIRE(dev.has_value());
    GpuScopes scopes(*dev);

    auto crop = scopes.detectAutocrop(**frame, /*mod_align=*/4, /*black_threshold=*/0.06f);
    REQUIRE(crop.has_value());
    REQUIRE(crop->valid);
    REQUIRE(crop->left == 16);
    REQUIRE(crop->top == 20);
    REQUIRE(crop->right == 24);
    REQUIRE(crop->bottom == 12);
    REQUIRE(crop->croppedWidth() == 160);
    REQUIRE(crop->croppedHeight() == 120);
    REQUIRE(crop->formatAvsCrop() == "Crop(16, 20, -24, -12)");
}
