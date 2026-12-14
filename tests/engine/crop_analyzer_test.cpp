#include "avs/AvsLibrary.h"
#include "avs/AvsPixelFormat.h"
#include "avs/FrameBuffer.h"
#include "engine/CropAnalyzer.h"
#include "engine/FrameCache.h"
#include "engine/FrameScheduler.h"
#include "engine/InProcessSession.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <future>
#include <vector>

using namespace avsprism::avs;
using namespace avsprism::engine;

namespace {

std::shared_ptr<FrameBuffer> makeYv12FrameWithBars(int w, int h, int left, int top, int right,
                                                   int bottom, std::uint8_t active_y = 180,
                                                   std::uint8_t bar_y = 16) {
    const auto fmt = describePixelFormat(AVS_CS_YV12);
    auto fb = FrameBuffer::allocate(0, w, h, fmt);
    REQUIRE(fb != nullptr);
    for (int y = 0; y < h; ++y) {
        std::uint8_t* row = fb->mutablePlaneRow(0, y);
        const bool in_y = (y >= top && y < h - bottom);
        for (int x = 0; x < w; ++x) {
            const bool in_x = (x >= left && x < w - right);
            row[x] = (in_y && in_x) ? active_y : bar_y;
        }
    }
    for (int p : {1, 2}) {
        auto bytes = fb->mutablePlaneBytes(p);
        std::fill(bytes.begin(), bytes.end(), std::uint8_t{128});
    }
    return fb;
}

}  // namespace

TEST_CASE("CropAnalyzer detects exact bars across YV12, 10-bit YUV, bottom-up RGB32, and YUY2",
          "[engine][crop]") {
    SECTION("8-bit limited YV12 with asymmetric bars and minor bar compression noise") {
        auto fb = makeYv12FrameWithBars(320, 240, 16, 28, 24, 36);
        // Sprinkle faint Y=20 compression ringing inside top/bottom bars (below threshold)
        fb->mutablePlaneRow(0, 4)[10] = 22;
        fb->mutablePlaneRow(0, 235)[100] = 24;

        const auto s = analyzeFrameCrop(*fb);
        REQUIRE(s.has_content);
        CHECK(s.margins.left == 16);
        CHECK(s.margins.top == 28);
        CHECK(s.margins.right == 24);
        CHECK(s.margins.bottom == 36);
    }

    SECTION("10-bit planar YUV420P10 limited range") {
        const auto fmt = describePixelFormat(AVS_CS_YUV420P10);
        auto fb = FrameBuffer::allocate(0, 240, 180, fmt);
        REQUIRE(fb != nullptr);
        const std::uint16_t black10 = 64;   // 16 << 2
        const std::uint16_t bright10 = 700;
        for (int y = 0; y < 180; ++y) {
            auto* row = reinterpret_cast<std::uint16_t*>(fb->mutablePlaneRow(0, y));
            const bool in_y = (y >= 20 && y < 180 - 30);
            for (int x = 0; x < 240; ++x) {
                const bool in_x = (x >= 12 && x < 240 - 18);
                row[x] = (in_y && in_x) ? bright10 : black10;
            }
        }
        const auto s = analyzeFrameCrop(*fb);
        REQUIRE(s.has_content);
        CHECK(s.margins.left == 12);
        CHECK(s.margins.top == 20);
        CHECK(s.margins.right == 18);
        CHECK(s.margins.bottom == 30);
    }

    SECTION("Packed bottom-up RGB32 handles asymmetric top vs bottom bars accurately") {
        const auto fmt = describePixelFormat(AVS_CS_BGR32);
        REQUIRE(fmt.is_bottom_up);
        auto fb = FrameBuffer::allocate(0, 200, 160, fmt);
        REQUIRE(fb != nullptr);
        std::fill(fb->storage.begin(), fb->storage.end(), std::uint8_t{0});

        // Paint active region: logical top=14, bottom=42, left=10, right=26
        for (int logical_y = 14; logical_y < 160 - 42; ++logical_y) {
            const int storage_y = 160 - 1 - logical_y;
            std::uint8_t* row = fb->mutablePlaneRow(0, storage_y);
            for (int x = 10; x < 200 - 26; ++x) {
                row[x * 4 + 0] = 60;
                row[x * 4 + 1] = 160;
                row[x * 4 + 2] = 200;
                row[x * 4 + 3] = 255;
            }
        }
        const auto s = analyzeFrameCrop(*fb);
        REQUIRE(s.has_content);
        CHECK(s.margins.left == 10);
        CHECK(s.margins.top == 14);
        CHECK(s.margins.right == 26);
        CHECK(s.margins.bottom == 42);
    }

    SECTION("Packed YUY2 detects letterbox bars") {
        const auto fmt = describePixelFormat(AVS_CS_YUY2);
        auto fb = FrameBuffer::allocate(0, 160, 120, fmt);
        REQUIRE(fb != nullptr);
        for (int y = 0; y < 120; ++y) {
            std::uint8_t* row = fb->mutablePlaneRow(0, y);
            const std::uint8_t luma = (y >= 16 && y < 100) ? 190 : 16;
            for (int x = 0; x < 160; x += 2) {
                row[x * 2 + 0] = luma;
                row[x * 2 + 1] = 128;
                row[x * 2 + 2] = luma;
                row[x * 2 + 3] = 128;
            }
        }
        const auto s = analyzeFrameCrop(*fb);
        REQUIRE(s.has_content);
        CHECK(s.margins.left == 0);
        CHECK(s.margins.top == 16);
        CHECK(s.margins.right == 0);
        CHECK(s.margins.bottom == 20);
    }

    SECTION("Completely black frame reports has_content == false") {
        auto black = makeYv12FrameWithBars(160, 120, 0, 0, 0, 0, /*active_y=*/16, /*bar_y=*/16);
        const auto s = analyzeFrameCrop(*black);
        CHECK(!s.has_content);
    }
}

TEST_CASE("CropAnalyzer multi-frame sampling, alignment, and format rules", "[engine][crop]") {
    SECTION("selectSampleFrames returns sorted unique frames across [5%, 95%]") {
        const auto frames = selectSampleFrames(74408, 10, 18822);
        REQUIRE(frames.size() == 10);
        CHECK(std::is_sorted(frames.begin(), frames.end()));
        CHECK(frames.front() >= 3000);
        CHECK(frames.back() <= 71000);
        CHECK(std::adjacent_find(frames.begin(), frames.end()) == frames.end());

        const auto single = selectSampleFrames(500, 1, 123);
        REQUIRE(single == std::vector<int>{123});

        const auto tiny = selectSampleFrames(4, 10, 0);
        REQUIRE(tiny == std::vector<int>{0, 1, 2, 3});
    }

    SECTION("combineAutocropSamples ignores black fades and takes minimum margin") {
        const auto yv12 = describePixelFormat(AVS_CS_YV12);
        std::vector<FrameCropSample> samples = {
            {.margins = {}, .frame_width = 1920, .frame_height = 1080, .has_content = false},
            {.margins = {0, 180, 0, 220}, .frame_width = 1920, .frame_height = 1080, .has_content = true},
            {.margins = {0, 138, 0, 138}, .frame_width = 1920, .frame_height = 1080, .has_content = true},
        };
        // With mod 16: 1080 - 138 - 138 = 804 -> +2 top, +2 bottom -> 140/140 -> 800 (exact mod 16!)
        const auto res16 = combineAutocropSamples(samples, 1920, 1080, 16, yv12);
        REQUIRE(res16.valid);
        CHECK(res16.analyzed_frames == 3);
        CHECK(res16.content_frames == 2);
        CHECK(res16.margins == CropMargins{0, 140, 0, 140});
        CHECK(res16.margins.croppedHeight(1080) == 800);
        CHECK(dimensionModulus(800) == 16);

        // With mod 1: exact 138/138 preserved
        const auto res1 = combineAutocropSamples(samples, 1920, 1080, 1, yv12);
        REQUIRE(res1.valid);
        CHECK(res1.margins == CropMargins{0, 138, 0, 138});
    }

    SECTION("alignCropMargins never invents bars on an uncropped 1080p frame under mod 16") {
        const auto yv12 = describePixelFormat(AVS_CS_YV12);
        const auto aligned = alignCropMargins({0, 0, 0, 0}, 1920, 1080, 16, yv12);
        CHECK(aligned == CropMargins{0, 0, 0, 0});
    }

    SECTION("Format alignment checks YV12 even requirement vs RGB32 mod 1") {
        const auto yv12 = describePixelFormat(AVS_CS_YV12);
        const auto rgb32 = describePixelFormat(AVS_CS_BGR32);
        CHECK(requiredAlignmentForFormat(yv12).x_mod == 2);
        CHECK(requiredAlignmentForFormat(yv12).y_mod == 2);
        CHECK(requiredAlignmentForFormat(rgb32).x_mod == 1);
        CHECK(requiredAlignmentForFormat(rgb32).y_mod == 1);

        CHECK(!satisfiesFormatAlignment({1, 0, 0, 0}, 1920, 1080, yv12));
        CHECK(satisfiesFormatAlignment({2, 140, 0, 200}, 1920, 1080, yv12));
        CHECK(satisfiesFormatAlignment({1, 139, 0, 201}, 1920, 1080, rgb32));
        CHECK(formatCropCall({0, 140, 0, 200}) == "Crop(0, 140, 0, -200)");
        CHECK(formatCropCall({16, 20, 24, 12}) == "Crop(16, 20, -24, -12)");
    }
}

TEST_CASE("CropAnalyzer inserts, replaces, and preserves comments/strings accurately",
          "[engine][crop]") {
    const CropMargins m{0, 140, 0, 200};

    SECTION("AtScriptEnd appends cleanly preserving CRLF") {
        const std::string src = "FFVideoSource(\"clip.mkv\")\r\nFFInfo()";
        const auto edit = applyCropCommandToScript(src, 0, m, CropInsertMode::AtScriptEnd);
        CHECK(edit.script_modified);
        CHECK(!edit.replaced_existing);
        CHECK(edit.updated_script == "FFVideoSource(\"clip.mkv\")\r\nFFInfo()\r\nCrop(0, 140, 0, -200)\r\n");
    }

    SECTION("AtCursor inserts cleanly at line start and mid-line") {
        const std::string src = "ColorBarsHD()\nTweak(sat=1.2)\n";
        const std::size_t line2_start = src.find("Tweak");
        const auto edit = applyCropCommandToScript(src, line2_start, m, CropInsertMode::AtCursor);
        CHECK(edit.updated_script == "ColorBarsHD()\nCrop(0, 140, 0, -200)\nTweak(sat=1.2)\n");
    }

    SECTION("ReplaceExistingOrEnd replaces last active Crop while ignoring comments & strings") {
        const std::string src =
            "ColorBarsHD()\n"
            "# Crop(10, 10, -10, -10)\n"
            "Subtitle(\"Crop(1, 2, -3, -4)\")\n"
            "Crop(8, 16, -8, -16)\n"
            "Prefetch(4)\n";
        const auto edit =
            applyCropCommandToScript(src, 0, m, CropInsertMode::ReplaceExistingOrEnd);
        CHECK(edit.script_modified);
        CHECK(edit.replaced_existing);
        CHECK(edit.updated_script ==
              "ColorBarsHD()\n"
              "# Crop(10, 10, -10, -10)\n"
              "Subtitle(\"Crop(1, 2, -3, -4)\")\n"
              "Crop(0, 140, 0, -200)\n"
              "Prefetch(4)\n");
    }

    SECTION("ReplaceExistingOrEnd falls back to AtScriptEnd if only commented Crop exists") {
        const std::string src = "ColorBarsHD()\n# Crop(4, 4, -4, -4)\n";
        const auto edit =
            applyCropCommandToScript(src, 0, m, CropInsertMode::ReplaceExistingOrEnd);
        CHECK(edit.script_modified);
        CHECK(!edit.replaced_existing);
        CHECK(edit.updated_script == "ColorBarsHD()\n# Crop(4, 4, -4, -4)\nCrop(0, 140, 0, -200)\n");
    }

    SECTION("CopyToClipboard leaves script untouched") {
        const std::string src = "ColorBarsHD()\n";
        const auto edit = applyCropCommandToScript(src, 0, m, CropInsertMode::CopyToClipboard);
        CHECK(!edit.script_modified);
        CHECK(edit.updated_script == src);
        CHECK(edit.crop_statement == "Crop(0, 140, 0, -200)");
    }
}

TEST_CASE("FrameScheduler::fetchFrameForAnalysis supports live multi-frame AviSynth+ Auto-crop",
          "[engine][crop][avs]") {
    auto lib = AvsLibrary::load();
    if (!lib.has_value()) {
        SKIP("AviSynth.dll not available");
    }

    auto cache = std::make_shared<FrameCache>(64ULL * 1024ULL * 1024ULL);
    FrameScheduler scheduler(std::make_unique<InProcessSession>(*lib), cache);

    std::promise<std::expected<CompileOutcome, ScriptError>> compiled_prom;
    auto compiled_fut = compiled_prom.get_future();
    scheduler.setCallbacks({
        .on_compiled =
            [&](std::uint64_t, std::expected<CompileOutcome, ScriptError> out) {
                compiled_prom.set_value(std::move(out));
            },
    });

    // 320x240 YV12 clip: first 5 frames black, remaining frames bright with 24px top, 32px bottom,
    // 16px left, 20px right black borders.
    const std::string script = R"(
        black = BlankClip(length=5, width=320, height=240, pixel_type="YV12", color=$000000)
        body  = BlankClip(length=25, width=284, height=184, pixel_type="YV12", color=$C0C0C0)
                \ .AddBorders(16, 24, 20, 32, color=$000000)
        black + body
    )";
    const auto rev = scheduler.compileScript(script);
    const auto outcome = compiled_fut.get();
    REQUIRE(outcome.has_value());
    REQUIRE(outcome->clip_info.has_value());
    const auto& ci = *outcome->clip_info;
    REQUIRE(ci.width == 320);
    REQUIRE(ci.height == 240);

    const auto sample_frames = selectSampleFrames(ci.num_frames, 8, 0);
    std::vector<FrameCropSample> samples;
    for (int f : sample_frames) {
        auto frame_res = scheduler.fetchFrameForAnalysis(f, rev);
        REQUIRE(frame_res.has_value());
        samples.push_back(analyzeFrameCrop(**frame_res));
    }

    const auto summary = combineAutocropSamples(samples, ci.width, ci.height, 4, ci.format);
    REQUIRE(summary.valid);
    CHECK(summary.margins == CropMargins{16, 24, 20, 32});
    CHECK(formatCropCall(summary.margins) == "Crop(16, 24, -20, -32)");

    // Stale revision must be rejected safely
    const auto stale = scheduler.fetchFrameForAnalysis(0, rev + 99);
    CHECK(!stale.has_value());
}
