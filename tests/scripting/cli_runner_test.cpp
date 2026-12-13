#include "scripting/CliToolRunner.h"

#include <catch2/catch_test_macros.hpp>

#include <mutex>

using namespace avsprism::scripting;

TEST_CASE("expandCliCommandTemplate substitutes script, dir, stem, and clip variables",
          "[scripting][cli]") {
    CliToolVariables vars;
    vars.script_path = R"(C:\Videos\episode01.avs)";
    vars.width = 1920;
    vars.height = 1080;
    vars.num_frames = 2400;
    vars.fps = 23.976;

    const std::string cmd = expandCliCommandTemplate(
        "ffmpeg -i \"{script}\" -s {width}x{height} -r {fps} \"{dir}\\{stem}.mkv\"", vars);
    REQUIRE(cmd == R"(ffmpeg -i "C:\Videos\episode01.avs" -s 1920x1080 -r 23.976 "C:\Videos\episode01.mkv")");
    REQUIRE_FALSE(defaultCliToolPresets().empty());
}

TEST_CASE("CliToolRunner executes Windows subprocess and streams stdout asynchronously",
          "[scripting][cli]") {
    CliToolRunner runner;
    std::mutex out_mutex;
    std::string captured;
    int final_code = -1;
    bool was_cancelled = true;

    auto res = runner.start(
        "cmd.exe /c echo AvsPrism_CLI_OK", {},
        [&](std::string_view chunk) {
            std::scoped_lock lock(out_mutex);
            captured.append(chunk);
        },
        [&](int code, bool cancelled) {
            final_code = code;
            was_cancelled = cancelled;
        });
    REQUIRE(res.has_value());
    runner.wait();

    REQUIRE_FALSE(runner.isRunning());
    REQUIRE(final_code == 0);
    REQUIRE_FALSE(was_cancelled);
    REQUIRE(captured.find("AvsPrism_CLI_OK") != std::string::npos);
}
