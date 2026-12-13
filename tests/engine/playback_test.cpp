#include "engine/PlaybackController.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace avsprism::engine;

TEST_CASE("PlaybackController paces rational NTSC film FPS and A-B loops accurately",
          "[engine][playback]") {
    double fake_now = 10.0;
    PlaybackController ctrl;
    ctrl.setClockSource([&fake_now]() { return fake_now; });
    ctrl.configureClip(100, 24000, 1001);
    REQUIRE(ctrl.nominalFps() == Catch::Approx(23.976023976).epsilon(1e-6));

    ctrl.setLoopRange(10, 14);
    ctrl.setLoopEnabled(true);
    ctrl.play(10);

    // 1.0 second at 23.976 fps = 23 frames -> wraps inside [10..14] (span 5): 10 + (23 % 5) = 13
    fake_now = 11.0;
    const auto f1 = ctrl.tick();
    REQUIRE(f1.has_value());
    REQUIRE(*f1 == 13);

    // Reverse playback wraps cleanly from 10 back to 14
    ctrl.setCurrentFrame(10);
    ctrl.setReverse(true);
    fake_now += 1.0 / ctrl.nominalFps() + 0.002;
    const auto rev_f = ctrl.tick();
    REQUIRE(rev_f.has_value());
    REQUIRE(*rev_f == 14);
}

TEST_CASE("PlaybackController PlayEveryFrame mode advances strictly 1 frame per step",
          "[engine][playback]") {
    double fake_now = 0.0;
    PlaybackController ctrl;
    ctrl.setClockSource([&fake_now]() { return fake_now; });
    ctrl.configureClip(10, 25, 1);
    ctrl.setMode(PlaybackMode::PlayEveryFrame);
    ctrl.setLoopEnabled(false);
    ctrl.play(7);

    // Even if 5 seconds pass, PlayEveryFrame advances only to 8
    fake_now = 5.0;
    REQUIRE(ctrl.tick() == 8);
    fake_now = 10.0;
    REQUIRE(ctrl.tick() == 9);
    fake_now = 15.0;
    REQUIRE_FALSE(ctrl.tick().has_value());
    REQUIRE(ctrl.state() == PlaybackState::Paused);
}
