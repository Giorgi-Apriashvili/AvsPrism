#include "render/Colorimetry.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace avsprism::avs;
using namespace avsprism::render;

TEST_CASE("Colorimetry resolves frame properties, resolution defaults, and manual overrides",
          "[render][colorimetry]") {
    auto hd_fb = FrameBuffer::allocate(0, 1920, 1080, describePixelFormat(AVS_CS_YUV420P10));
    REQUIRE(hd_fb != nullptr);

    // No props -> HD defaults to BT.709 Limited
    const auto def_res = resolveColorimetry(*hd_fb);
    REQUIRE(def_res.matrix == ColorMatrix::Bt709);
    REQUIRE(def_res.range == ColorRange::Limited);
    REQUIRE_FALSE(def_res.is_hdr_source);

    // Frame properties drive BT.2020 + Full Range + PQ HDR
    hd_fb->properties.set("_Matrix", FramePropertyValue{.kind = FramePropertyValue::Kind::Int,
                                                        .ints = {9},
                                                        .element_count = 1});
    hd_fb->properties.set("_ColorRange", FramePropertyValue{.kind = FramePropertyValue::Kind::Int,
                                                            .ints = {0},
                                                            .element_count = 1});
    hd_fb->properties.set("_Transfer", FramePropertyValue{.kind = FramePropertyValue::Kind::Int,
                                                          .ints = {16},
                                                          .element_count = 1});

    const auto prop_res = resolveColorimetry(*hd_fb);
    REQUIRE(prop_res.matrix == ColorMatrix::Bt2020Ncl);
    REQUIRE(prop_res.range == ColorRange::Full);
    REQUIRE(prop_res.transfer == TransferFunction::Pq);
    REQUIRE(prop_res.is_hdr_source);

    // Manual override beats frame properties
    ColorimetryOverrides ov;
    ov.matrix = ColorMatrix::Bt601;
    ov.range = ColorRange::Limited;
    const auto ov_res = resolveColorimetry(*hd_fb, ov);
    REQUIRE(ov_res.matrix == ColorMatrix::Bt601);
    REQUIRE(ov_res.range == ColorRange::Limited);
}

TEST_CASE("buildFrameShaderParams computes exact 10-bit scale and 32-bit float chroma center",
          "[render][colorimetry]") {
    auto p10 = FrameBuffer::allocate(0, 128, 64, describePixelFormat(AVS_CS_YUV420P10));
    const auto params10 = buildFrameShaderParams(*p10);
    REQUIRE(params10.range_params[0] == Catch::Approx(65535.0f / 1023.0f).epsilon(1e-5f));
    REQUIRE(params10.range_params[3] == Catch::Approx(512.0f / 1023.0f).epsilon(1e-5f));

    auto ps = FrameBuffer::allocate(0, 128, 64, describePixelFormat(AVS_CS_YUV420PS));
    const auto params32f = buildFrameShaderParams(*ps);
    REQUIRE(params32f.range_params[0] == Catch::Approx(1.0f));
    REQUIRE(params32f.range_params[3] == Catch::Approx(0.0f));  // float UV centered at 0.0
}
