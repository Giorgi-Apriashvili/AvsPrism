#include "engine/AppSettings.h"
#include "engine/ResizeCalculator.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

using namespace avsprism::engine;

TEST_CASE("ResizeCalculator matches AvsPmod 1920x1080 mod16 math and low-error << / >> search",
          "[engine][resize]") {
    ResizeCalcInput in{.width = 1920, .height = 1080, .par = {1, 1}};
    ResizeCalcConfig cfg;  // defaults: 1:1, 16x16, 25%-200%, 0.3%

    const auto cands = generateResizeCandidates(in, cfg);
    REQUIRE(!cands.empty());
    CHECK(cands.front().width == 480);   // 25% of 1920
    CHECK(cands.back().width == 3840);   // 200% of 1920

    const int def_idx = findDefaultResizeCandidateIndex(cands);
    REQUIRE(def_idx >= 0);
    const auto& c100 = cands[static_cast<std::size_t>(def_idx)];
    CHECK(c100.width == 1920);
    CHECK(c100.height == 1088);
    CHECK(c100.pixel_count == 2088960);
    CHECK(c100.ar_error_pct == Catch::Approx(0.7353).margin(0.01));
    CHECK(!c100.within_error_limit);

    // << jumps down to 1792x1008 (0.00% AR error) or another <= 0.3% candidate
    const auto prev_idx = findPrevLowErrorCandidate(cands, def_idx, cfg.max_ar_error_pct);
    REQUIRE(prev_idx.has_value());
    const auto& prev = cands[static_cast<std::size_t>(*prev_idx)];
    CHECK(prev.width < 1920);
    CHECK(prev.ar_error_pct <= cfg.max_ar_error_pct + 1e-6);

    // >> jumps up to 2048x1152 (0.00% AR error) or another <= 0.3% candidate
    const auto next_idx = findNextLowErrorCandidate(cands, def_idx, cfg.max_ar_error_pct);
    REQUIRE(next_idx.has_value());
    const auto& next = cands[static_cast<std::size_t>(*next_idx)];
    CHECK(next.width > 1920);
    CHECK(next.ar_error_pct <= cfg.max_ar_error_pct + 1e-6);
}

TEST_CASE("ResizeCalculator handles anamorphic PAR, DAR derivation, and DGIndex .d2v files",
          "[engine][resize]") {
    // 720x480 NTSC 16:9 DVD -> PAR 32:27 -> square pixels (1:1) mod 2x2
    const auto par = computeParFromDar(720, 480, 16, 9);
    CHECK(par == RationalPar{32, 27});

    ResizeCalcInput dvd{.width = 720, .height = 480, .par = par};
    ResizeCalcConfig cfg;
    cfg.block_w = 2;
    cfg.block_h = 2;
    const auto cands = generateResizeCandidates(dvd, cfg);
    const int idx = findDefaultResizeCandidateIndex(cands);
    REQUIRE(idx >= 0);
    CHECK(cands[static_cast<std::size_t>(idx)].width == 854);
    CHECK(cands[static_cast<std::size_t>(idx)].height == 480);
    CHECK(cands[static_cast<std::size_t>(idx)].ar_error_pct < 0.1);

    // Parse DGIndex .d2v file
    const std::string d2v =
        "DGIndexProjectFile16\n"
        "1\n"
        "VTS_01_1.VOB\n\n"
        "Stream_Type=1\n"
        "Aspect_Ratio=16:9\n"
        "Picture_Size=720x480\n";
    const auto parsed = parseD2vAspectInfo(d2v);
    REQUIRE(parsed.has_value());
    CHECK(parsed->width == 720);
    CHECK(parsed->height == 480);
    CHECK(parsed->par == RationalPar{32, 27});
    CHECK(parsed->aspect_label == "16:9");

    // Standard presets & templates non-empty
    CHECK(standardParPresets().size() >= 8);
    CHECK(standardResizeTemplates().size() >= 6);
}

TEST_CASE("ResizeCalculator formats templates, edits scripts safely, and persists in AppSettings",
          "[engine][resize]") {
    CHECK(formatResizeCommand("Spline36Resize(%width%, %height%)", 1280, 720) ==
          "Spline36Resize(1280, 720)");

    const std::string script =
        "FFVideoSource(\"clip.mkv\")\n"
        "# LanczosResize(640, 360)\n"
        "Subtitle(\"Spline36Resize(1, 1)\")\n"
        "z_Spline36Resize(1920, 1080)\n"
        "Prefetch(4)\n";
    const auto rep = applyResizeCommandToScript(script, 0, "Spline36Resize(1280, 720)",
                                                CropInsertMode::ReplaceExistingOrEnd);
    CHECK(rep.script_modified);
    CHECK(rep.replaced_existing);
    CHECK(rep.updated_script ==
          "FFVideoSource(\"clip.mkv\")\n"
          "# LanczosResize(640, 360)\n"
          "Subtitle(\"Spline36Resize(1, 1)\")\n"
          "Spline36Resize(1280, 720)\n"
          "Prefetch(4)\n");

    const auto end_edit = applyResizeCommandToScript("ColorBarsHD()", 0,
                                                     "LanczosResize(1280, 720)",
                                                     CropInsertMode::AtScriptEnd);
    CHECK(end_edit.updated_script == "ColorBarsHD()\nLanczosResize(1280, 720)\n");

    // Round-trip persistence in AppSettings
    const auto tmp = std::filesystem::temp_directory_path() / "avsprism_resize_settings_test.ini";
    AppSettings s;
    s.resize_calc.target_par_num = 40;
    s.resize_calc.target_par_den = 33;
    s.resize_calc.block_w = 4;
    s.resize_calc.block_h = 2;
    s.resize_calc.min_percent = 50;
    s.resize_calc.max_percent = 150;
    s.resize_calc.max_ar_error_pct = 0.25;
    s.resize_calc.resize_template = "Spline36Resize(%width%, %height%)";
    REQUIRE(AppSettings::save(tmp, s).has_value());

    const auto loaded = AppSettings::load(tmp);
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    REQUIRE(loaded.has_value());
    CHECK(loaded->resize_calc == s.resize_calc);
}
