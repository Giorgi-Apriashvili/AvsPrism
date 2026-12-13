#include "avs/AvsPixelFormat.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_test_macros.hpp>

using namespace avsprism::avs;

TEST_CASE("Packed pixel formats are accurately described", "[avs][pixel_format]") {
    const auto rgb24 = describePixelFormat(AVS_CS_BGR24);
    REQUIRE(rgb24.isValid());
    REQUIRE(rgb24.name == "RGB24");
    REQUIRE(rgb24.family == ColorFamily::Rgb);
    REQUIRE(rgb24.is_packed);
    REQUIRE_FALSE(rgb24.is_planar);
    REQUIRE(rgb24.is_bottom_up);
    REQUIRE(rgb24.bits_per_component == 8);
    REQUIRE(rgb24.num_components == 3);
    REQUIRE(rgb24.planeRowBytes(0, 100) == 300);

    const auto rgb64 = describePixelFormat(AVS_CS_BGR64);
    REQUIRE(rgb64.isValid());
    REQUIRE(rgb64.name == "RGB64");
    REQUIRE(rgb64.has_alpha);
    REQUIRE(rgb64.bits_per_component == 16);
    REQUIRE(rgb64.planeRowBytes(0, 100) == 800);

    const auto yuy2 = describePixelFormat(AVS_CS_YUY2);
    REQUIRE(yuy2.isValid());
    REQUIRE(yuy2.name == "YUY2");
    REQUIRE(yuy2.is_yuy2);
    REQUIRE(yuy2.family == ColorFamily::Yuv);
    REQUIRE(yuy2.subsampling_w_log2 == 1);
    REQUIRE(yuy2.planeRowBytes(0, 100) == 200);
}

TEST_CASE("Planar YUV and YUVA formats including AviSynth+ 3.7.6 additions", "[avs][pixel_format]") {
    const auto yv12 = describePixelFormat(AVS_CS_YV12);
    REQUIRE(yv12.name == "YV12");
    REQUIRE(yv12.num_planes == 3);
    REQUIRE(yv12.planeWidth(0, 1920) == 1920);
    REQUIRE(yv12.planeWidth(1, 1920) == 960);
    REQUIRE(yv12.planeHeight(1, 1080) == 540);
    REQUIRE(yv12.planeRowBytes(1, 1920) == 960);

    const auto yuv420p10 = describePixelFormat(AVS_CS_YUV420P10);
    REQUIRE(yuv420p10.name == "YUV420P10");
    REQUIRE(yuv420p10.bits_per_component == 10);
    REQUIRE(yuv420p10.bytes_per_component == 2);
    REQUIRE(yuv420p10.planeRowBytes(0, 1920) == 3840);
    REQUIRE(yuv420p10.planeRowBytes(1, 1920) == 1920);

    const auto yuva444ps = describePixelFormat(AVS_CS_YUVA444PS);
    REQUIRE(yuva444ps.name == "YUVA444PS");
    REQUIRE(yuva444ps.isFloat());
    REQUIRE(yuva444ps.has_alpha);
    REQUIRE(yuva444ps.num_planes == 4);
    REQUIRE(yuva444ps.avs_plane_ids[3] == AVS_PLANAR_A);

    // AviSynth+ 3.7.6 (v13) additions: YUV(A) 4:4:0, 4:1:1, 4:1:0, YA
    const auto yuv440p16 = describePixelFormat(AVS_CS_YUV440P16);
    REQUIRE(yuv440p16.isValid());
    REQUIRE(yuv440p16.name == "YUV440P16");
    REQUIRE(yuv440p16.planeWidth(1, 640) == 640);
    REQUIRE(yuv440p16.planeHeight(1, 480) == 240);

    const auto yuva411p12 = describePixelFormat(AVS_CS_YUVA411P12);
    REQUIRE(yuva411p12.isValid());
    REQUIRE(yuva411p12.name == "YUVA411P12");
    REQUIRE(yuva411p12.planeWidth(1, 640) == 160);
    REQUIRE(yuva411p12.planeHeight(1, 480) == 480);

    const auto yuva410ps = describePixelFormat(AVS_CS_YUVA410PS);
    REQUIRE(yuva410ps.isValid());
    REQUIRE(yuva410ps.name == "YUVA410PS");
    REQUIRE(yuva410ps.planeWidth(1, 640) == 160);
    REQUIRE(yuva410ps.planeHeight(1, 480) == 120);

    const auto ya16 = describePixelFormat(AVS_CS_YA16);
    REQUIRE(ya16.isValid());
    REQUIRE(ya16.name == "YA16");
    REQUIRE(ya16.family == ColorFamily::Grey);
    REQUIRE(ya16.has_alpha);
    REQUIRE(ya16.num_planes == 2);
    REQUIRE(ya16.avs_plane_ids[0] == AVS_PLANAR_Y);
    REQUIRE(ya16.avs_plane_ids[1] == AVS_PLANAR_A);
}

TEST_CASE("Planar RGB/RGBA and audio sample descriptors", "[avs][pixel_format]") {
    const auto rgbap16 = describePixelFormat(AVS_CS_RGBAP16);
    REQUIRE(rgbap16.isValid());
    REQUIRE(rgbap16.name == "RGBAP16");
    REQUIRE(rgbap16.family == ColorFamily::Rgb);
    REQUIRE(rgbap16.is_planar);
    REQUIRE(rgbap16.has_alpha);
    REQUIRE(rgbap16.avs_plane_ids[0] == AVS_PLANAR_R);
    REQUIRE(rgbap16.avs_plane_ids[1] == AVS_PLANAR_G);
    REQUIRE(rgbap16.avs_plane_ids[2] == AVS_PLANAR_B);
    REQUIRE(rgbap16.avs_plane_ids[3] == AVS_PLANAR_A);

    REQUIRE_FALSE(describePixelFormat(AVS_CS_UNKNOWN).isValid());
    REQUIRE(audioSampleTypeName(AVS_SAMPLE_FLOAT) == "Float32");
    REQUIRE(audioSampleByteSize(AVS_SAMPLE_INT24) == 3);
}
