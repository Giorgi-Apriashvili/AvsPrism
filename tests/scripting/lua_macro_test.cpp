#include "scripting/LuaMacroHost.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace avsprism;
using namespace avsprism::scripting;

TEST_CASE("LuaMacroHost runs avsp bindings for script editing, frame props, pixels, and bookmarks",
          "[scripting][lua]") {
    std::string script = "ColorBarsHD()\n";
    int current_frame = 42;
    std::vector<std::pair<int, std::string>> bookmarks;
    std::vector<std::pair<int, int>> trims;

    auto frame = avs::FrameBuffer::allocate(42, 16, 16, avs::describePixelFormat(AVS_CS_RGBP));
    frame->properties.set("_Matrix", {.kind = avs::FramePropertyValue::Kind::Int, .ints = {1}});
    frame->mutablePlaneRow(0, 4)[4] = 200;
    frame->mutablePlaneRow(1, 4)[4] = 100;
    frame->mutablePlaneRow(2, 4)[4] = 50;

    avs::ClipInfo ci;
    ci.width = 1920;
    ci.height = 1080;
    ci.fps_num = 24000;
    ci.fps_den = 1001;
    ci.num_frames = 1000;
    ci.format = avs::describePixelFormat(AVS_CS_YUV420P10);

    MacroHostCallbacks cb{
        .get_text = [&]() { return script; },
        .set_text = [&](const std::string& s) { script = s; },
        .insert_text = [&](const std::string& s) { script += s; },
        .get_frame = [&]() { return current_frame; },
        .seek = [&](int f) { current_frame = f; },
        .get_clip_info = [&]() { return ci; },
        .get_current_frame = [&]() { return frame; },
        .toggle_bookmark = [&](int f, const std::string& t) { bookmarks.emplace_back(f, t); },
        .add_trim = [&](int a, int b) { trims.emplace_back(a, b); },
    };

    const char* lua_code = R"(
        local info = avsp.get_clip_info()
        local mat = avsp.get_frame_prop("_Matrix")
        local px = avsp.get_pixel(4, 4)
        print(string.format("%dx%d mat=%d R=%d G=%d B=%d", info.width, info.height, mat, px[1], px[2], px[3]))
        avsp.insert_text("Prefetch(4)\n")
        avsp.toggle_bookmark(avsp.get_frame(), "MacroMark")
        avsp.add_trim(0, 100)
        avsp.seek(120)
    )";

    LuaMacroHost host;
    const auto res = host.runMacro(lua_code, cb);
    REQUIRE(res.success);
    REQUIRE(res.output_log.find("1920x1080 mat=1 R=200 G=100 B=50") != std::string::npos);
    REQUIRE(script == "ColorBarsHD()\nPrefetch(4)\n");
    REQUIRE(current_frame == 120);
    REQUIRE(bookmarks.size() == 1);
    REQUIRE(bookmarks[0].first == 42);
    REQUIRE(bookmarks[0].second == "MacroMark");
    REQUIRE(trims.size() == 1);
}

TEST_CASE("LuaMacroHost aborts runaway infinite-loop macros cleanly via instruction budget",
          "[scripting][lua]") {
    LuaMacroHost host(/*instruction_limit=*/50'000ULL);
    const auto res = host.runMacro("while true do end", {});
    REQUIRE_FALSE(res.success);
    REQUIRE(res.error_message.find("instruction limit") != std::string::npos);
}
