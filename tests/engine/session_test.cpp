#include "engine/InProcessSession.h"

#include <catch2/catch_test_macros.hpp>

#include <format>

using namespace avsprism::avs;
using namespace avsprism::engine;

TEST_CASE("InProcessSession compiles scripts, discovers dynamic plugins, and cleanly reloads",
          "[engine][session]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());

    InProcessSession session(*lib);
    const std::string script1 = std::format(
        "LoadPlugin(\"{}\")\n"
        "BlankClip(length=10, width=64, height=32, pixel_type=\"YV12\", color_yuv=$308080)\n"
        "PrismCppGain(delta=15)\n",
        AVSPRISM_TEST_CPP_PLUGIN_PATH);

    auto c1 = session.compileScript(script1, "tab1.avs", 1);
    REQUIRE(c1.has_value());
    REQUIRE(c1->value_kind == EvalValueKind::Clip);
    REQUIRE(c1->clip_info.has_value());
    REQUIRE(c1->clip_info->width == 64);
    REQUIRE_FALSE(c1->discovered_plugins.empty());

    auto f1 = session.decodeFrame(3, 1);
    REQUIRE(f1.has_value());
    REQUIRE((*f1)->samplePixel(8, 8).int_values[0] == 0x30 + 15);

    // Reloading with a new revision cleanly resets environment and rejects stale revision decodes
    auto c2 = session.compileScript(
        "BlankClip(length=5, width=32, height=16, pixel_type=\"YV12\", color_yuv=$508080)",
        "tab1.avs", 2);
    REQUIRE(c2.has_value());
    REQUIRE(c2->clip_info->width == 32);

    REQUIRE_FALSE(session.decodeFrame(0, 1).has_value());
    auto f2 = session.decodeFrame(0, 2);
    REQUIRE(f2.has_value());
    REQUIRE((*f2)->samplePixel(4, 4).int_values[0] == 0x50);
}
