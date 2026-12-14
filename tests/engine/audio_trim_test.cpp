#include "avs/AvsLibrary.h"
#include "engine/AudioTrimHelper.h"
#include "engine/FrameCache.h"
#include "engine/FrameScheduler.h"
#include "engine/InProcessSession.h"
#include "engine/WasapiAudioEngine.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <future>
#include <numbers>
#include <vector>

using namespace avsprism::avs;
using namespace avsprism::engine;

TEST_CASE("AudioTrimHelper computes exact sample/frame loop windows for all three modes",
          "[engine][audio_trim]") {
    constexpr int kFrames = 2400;   // 100s at 24 fps
    constexpr double kFps = 24.0;
    constexpr int kRate = 48000;
    constexpr std::int64_t kSamples = 4800000;

    SECTION("FromCurrentFrame starts at anchor frame") {
        const auto w = computeAudioLoopWindow(240, kFrames, kFps, kRate, kSamples,
                                              AudioLoopMode::FromCurrentFrame, 2.0);
        REQUIRE(w.isValid());
        CHECK(w.anchor_frame == 240);
        CHECK(w.start_sample == 480000);   // 10.0s
        CHECK(w.end_sample == 576000);     // 12.0s
        CHECK(w.anchor_sample == 480000);
        CHECK(w.start_frame == 240);
        CHECK(w.end_frame == 287);
    }

    SECTION("ToCurrentFrame ends right after anchor frame and clamps cleanly near frame 0") {
        const auto w = computeAudioLoopWindow(240, kFrames, kFps, kRate, kSamples,
                                              AudioLoopMode::ToCurrentFrame, 1.5);
        REQUIRE(w.isValid());
        CHECK(w.end_sample == static_cast<std::int64_t>(std::llround((241.0 / kFps) * kRate)));
        CHECK(w.anchor_sample == w.end_sample);
        CHECK(w.start_sample ==
              static_cast<std::int64_t>(std::llround(((241.0 / kFps) - 1.5) * kRate)));

        const auto clamped = computeAudioLoopWindow(2, kFrames, kFps, kRate, kSamples,
                                                    AudioLoopMode::ToCurrentFrame, 2.0);
        REQUIRE(clamped.isValid());
        CHECK(clamped.start_sample == 0);
        CHECK(clamped.start_frame == 0);
    }

    SECTION("AroundCurrentFrame centers the loop around the cut frame") {
        const auto w = computeAudioLoopWindow(480, kFrames, kFps, kRate, kSamples,
                                              AudioLoopMode::AroundCurrentFrame, 2.0);
        REQUIRE(w.isValid());
        CHECK(w.anchor_sample == 960000);  // 20.0s
        CHECK(w.start_sample == 912000);   // 19.0s
        CHECK(w.end_sample == 1008000);    // 21.0s
    }
}

TEST_CASE("AudioTrimHelper extracts waveform peak envelopes from PCM and live AviSynth+ Tone()",
          "[engine][audio_trim]") {
    SECTION("Synthetic 16-bit PCM half-silence, half-sine produces distinct peak envelopes") {
        constexpr int kFrames = 2000;
        std::vector<std::int16_t> pcm(static_cast<std::size_t>(kFrames) * 2U, 0);
        for (int i = 1000; i < kFrames; ++i) {
            const double ph = 2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / 48000.0;
            const auto v = static_cast<std::int16_t>(std::lround(std::sin(ph) * 30000.0));
            pcm[static_cast<std::size_t>(i) * 2U] = v;
            pcm[static_cast<std::size_t>(i) * 2U + 1U] = v;
        }
        const auto peaks = computeWaveformEnvelope(pcm.data(), kFrames, 2, AVS_SAMPLE_INT16, 20);
        REQUIRE(peaks.size() == 20);
        // First half is silent
        CHECK(peaks[2].rms == Catch::Approx(0.0f).margin(1e-5f));
        // Second half has strong sine wave energy
        CHECK(peaks[15].max_val > 0.85f);
        CHECK(peaks[15].min_val < -0.85f);
        CHECK(peaks[15].rms > 0.5f);
    }

    SECTION("Live AviSynth+ AudioDub + Tone waveform extraction via FrameScheduler::readAudio") {
        auto lib = AvsLibrary::load();
        if (!lib.has_value()) {
            SKIP("AviSynth.dll not available");
        }
        auto cache = std::make_shared<FrameCache>(16ULL * 1024ULL * 1024ULL);
        FrameScheduler sched(std::make_unique<InProcessSession>(*lib), cache);
        std::promise<std::expected<CompileOutcome, ScriptError>> prom;
        auto fut = prom.get_future();
        sched.setCallbacks({
            .on_compiled = [&](std::uint64_t, std::expected<CompileOutcome, ScriptError> out) {
                prom.set_value(std::move(out));
            },
        });
        (void)sched.compileScript(
            "v = BlankClip(length=72, width=160, height=90, fps=24, pixel_type=\"YV12\")\n"
            "a = Tone(length=3.0, frequency=440.0, samplerate=48000, channels=2, level=0.8)\n"
            "AudioDub(v, a)\n");
        const auto outcome = fut.get();
        REQUIRE(outcome.has_value());
        REQUIRE(outcome->clip_info.has_value());
        const auto& ci = *outcome->clip_info;
        REQUIRE(ci.has_audio);
        REQUIRE(ci.audio_sample_rate == 48000);

        const auto win = computeAudioLoopWindow(24, ci.num_frames, ci.fps(), ci.audio_sample_rate,
                                                ci.num_audio_samples,
                                                AudioLoopMode::FromCurrentFrame, 0.5);
        REQUIRE(win.isValid());
        const int bps = audioSampleByteSize(ci.audio_sample_type);
        std::vector<std::uint8_t> raw(
            static_cast<std::size_t>(win.sampleCount()) * ci.audio_channels * bps);
        REQUIRE(sched.readAudio(raw.data(), win.start_sample, win.sampleCount()).has_value());

        const auto peaks = computeWaveformEnvelope(raw.data(), static_cast<int>(win.sampleCount()),
                                                   ci.audio_channels, ci.audio_sample_type, 32);
        REQUIRE(peaks.size() == 32);
        CHECK(peaks[16].max_val > 0.7f);
        CHECK(peaks[16].rms > 0.45f);
    }
}

TEST_CASE("AudioTrimHelper formats Trim/AudioTrim commands, timecodes, and WASAPI loop state",
          "[engine][audio_trim]") {
    CHECK(formatAudioTrimCommand(120, 480, 24.0, AudioTrimFormat::VideoTrim) == "Trim(120, 480)");
    CHECK(formatAudioTrimCommand(480, 120, 24.0, AudioTrimFormat::VideoTrimPadFalse) ==
          "Trim(120, 480, pad=false)");
    CHECK(formatAudioTrimCommand(24, 47, 24.0, AudioTrimFormat::AudioTrimSeconds) ==
          "AudioTrim(1.000, 2.000)");
    CHECK(formatDurationTimecode(65.25) == "01:05.250");
    CHECK(formatDurationTimecode(3661.5) == "01:01:01.500");

    const auto edit = applyTrimCommandToScript("ColorBarsHD()\r\n", 0, "Trim(10, 200)",
                                               CropInsertMode::AtScriptEnd);
    CHECK(edit.script_modified);
    CHECK(edit.updated_script == "ColorBarsHD()\r\nTrim(10, 200)\r\n");

    WasapiAudioEngine engine;
    CHECK(!engine.isLooping());
    engine.setLoopWindow(48000, 96000, 4800);
    CHECK(engine.isLooping());
    engine.clearLoopWindow();
    CHECK(!engine.isLooping());
}
