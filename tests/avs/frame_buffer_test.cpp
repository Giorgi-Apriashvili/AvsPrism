#include "avs/FrameBuffer.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstring>

using namespace avsprism::avs;

TEST_CASE("FrameProperties stores and queries colorimetry metadata cleanly", "[avs][frame_buffer]") {
    FrameProperties props;
    props.set("_Matrix", FramePropertyValue{.kind = FramePropertyValue::Kind::Int,
                                            .ints = {1},
                                            .element_count = 1});
    props.set("_ColorRange", FramePropertyValue{.kind = FramePropertyValue::Kind::Int,
                                                .ints = {1},
                                                .element_count = 1});
    props.set("_PictType", FramePropertyValue{.kind = FramePropertyValue::Kind::Utf8String,
                                              .strings = {"I"},
                                              .element_count = 1});

    REQUIRE(props.matrix() == 1);
    REQUIRE(props.colorRange() == 1);
    REQUIRE(props.pictType() == "I");
    REQUIRE_FALSE(props.transfer().has_value());
    REQUIRE(props.find("_Matrix")->formatDisplay() == "1");
}

TEST_CASE("FrameBuffer allocates aligned planes and samples planar YUV10 & packed RGB24",
          "[avs][frame_buffer]") {
    const auto fmt = describePixelFormat(AVS_CS_YUV420P10);
    auto fb = FrameBuffer::allocate(7, 16, 8, fmt, 42);
    REQUIRE(fb != nullptr);
    REQUIRE(fb->isValid());
    REQUIRE(fb->planes[0].pitch % static_cast<int>(FrameBuffer::kRowAlignment) == 0);
    REQUIRE(fb->planes[1].width == 8);
    REQUIRE(fb->planes[1].height == 4);

    std::uint16_t y_val = 512;
    std::uint16_t u_val = 400;
    std::uint16_t v_val = 620;
    std::memcpy(fb->mutablePlaneRow(0, 2) + 4 * 2, &y_val, 2);
    std::memcpy(fb->mutablePlaneRow(1, 1) + 2 * 2, &u_val, 2);
    std::memcpy(fb->mutablePlaneRow(2, 1) + 2 * 2, &v_val, 2);

    const auto sample = fb->samplePixel(4, 2);
    REQUIRE(sample.valid);
    REQUIRE_FALSE(sample.is_float);
    REQUIRE(sample.component_count == 3);
    REQUIRE(sample.int_values[0] == 512);
    REQUIRE(sample.int_values[1] == 400);
    REQUIRE(sample.int_values[2] == 620);

    // Bottom-up packed RGB24 test (top row y=0 lives at storage row height-1)
    const auto rgb_fmt = describePixelFormat(AVS_CS_BGR24);
    auto rgb = FrameBuffer::allocate(0, 4, 4, rgb_fmt);
    REQUIRE(rgb != nullptr);
    std::uint8_t* bottom_row = rgb->mutablePlaneRow(0, 3);  // logical y = 0
    bottom_row[3] = 10;  // B at x=1
    bottom_row[4] = 20;  // G at x=1
    bottom_row[5] = 30;  // R at x=1
    const auto rgb_sample = rgb->samplePixel(1, 0);
    REQUIRE(rgb_sample.valid);
    REQUIRE(rgb_sample.int_values[0] == 30);
    REQUIRE(rgb_sample.int_values[1] == 20);
    REQUIRE(rgb_sample.int_values[2] == 10);
}
