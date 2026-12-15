#include "engine/ExtensionTemplates.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using namespace avsprism::engine;

TEST_CASE("ExtensionTemplateSet defaults cover AvsPmod extensions and normalize properly",
          "[engine][templates]") {
    const auto def = ExtensionTemplateSet::defaults();
    REQUIRE_FALSE(def.customized);
    REQUIRE(def.entries.size() >= 20);

    // Every extension shown in AvsPmod's Extension Templates list is present
    for (const char* ext :
         {"avi", "avs", "bmp", "d2v", "dga", "dgi", "jpg", "mkv", "mp4", "mpg", "png", "*"}) {
        INFO("Checking default extension: " << ext);
        REQUIRE(def.findForExtension(ext) != nullptr);
    }

    // Wildcard fallback "*" is sorted last
    REQUIRE(def.entries.back().extension == "*");

    // Normalization handles leading dots, uppercase, whitespace, and rejects invalid forms
    REQUIRE(ExtensionTemplateSet::normalizeExtension(".MKV") == "mkv");
    REQUIRE(ExtensionTemplateSet::normalizeExtension("  ..D2V  ") == "d2v");
    REQUIRE(ExtensionTemplateSet::normalizeExtension(" * ") == "*");
    REQUIRE(ExtensionTemplateSet::normalizeExtension("").empty());
    REQUIRE(ExtensionTemplateSet::normalizeExtension("...").empty());
    REQUIRE(ExtensionTemplateSet::normalizeExtension("m kv").empty());
    REQUIRE(ExtensionTemplateSet::normalizeExtension("a=b").empty());
    REQUIRE(ExtensionTemplateSet::normalizeExtension("dir/mkv").empty());

    // Case-insensitive lookup and fallback resolution
    REQUIRE(def.findForExtension(".AVI")->tmpl == "AVISource(***)");
    REQUIRE(def.findForExtension("AVS")->tmpl == "Import(***)");
    const auto* unknown = def.resolveForPath(std::filesystem::path(L"C:\\clip\\foo.xyz"));
    REQUIRE(unknown != nullptr);
    REQUIRE(unknown->extension == "*");
}

TEST_CASE("ExtensionTemplateSet supports add, update, and remove operations",
          "[engine][templates]") {
    auto set = ExtensionTemplateSet::defaults();
    REQUIRE(set.setTemplate(".HEVC", "LWLibavVideoSource(***)"));
    REQUIRE(set.customized);
    REQUIRE(set.findForExtension("hevc") != nullptr);
    REQUIRE(set.findForExtension("hevc")->tmpl == "LWLibavVideoSource(***)");

    // Update existing entry normalizes CRLF -> LF
    REQUIRE(set.setTemplate("mkv", "FFVideoSource(***)\r\n#AudioDub(last, FFAudioSource(***))"));
    REQUIRE(set.findForExtension("mkv")->tmpl ==
            "FFVideoSource(***)\n#AudioDub(last, FFAudioSource(***))");

    // Invalid extension is rejected
    REQUIRE_FALSE(set.setTemplate("bad ext", "AVISource(***)"));

    // Remove existing vs missing
    REQUIRE(set.removeExtension(".hevc"));
    REQUIRE(set.findForExtension("hevc") == nullptr);
    REQUIRE_FALSE(set.removeExtension("hevc"));
}

TEST_CASE("expandExtensionTemplate expands ***, [***], smart quotes, and preserves sliders",
          "[engine][templates]") {
    const std::filesystem::path media(L"E:\\Videos\\Live\\clip 01.mkv");
    const std::filesystem::path same_dir(L"E:\\Videos\\Live");
    const std::filesystem::path parent_dir(L"E:\\Videos");
    const std::filesystem::path other_drive(L"C:\\Scripts");

    SECTION("Standard AvsPmod unquoted *** wraps in quotes across multi-line template") {
        const auto res = expandExtensionTemplate(
            "DirectShowSource(***)\n#v=LWLibavVideoSource(***)\n#a=LWLibavAudioSource(***)\n"
            "#AudioDub(v, a)",
            TemplateExpandOptions{.file_path = media, .script_dir = same_dir});
        REQUIRE(res.expanded_text ==
                "DirectShowSource(\"E:\\Videos\\Live\\clip 01.mkv\")\n"
                "#v=LWLibavVideoSource(\"E:\\Videos\\Live\\clip 01.mkv\")\n"
                "#a=LWLibavAudioSource(\"E:\\Videos\\Live\\clip 01.mkv\")\n"
                "#AudioDub(v, a)");
    }

    SECTION("Already-quoted \"***\" and \"[***]\" avoid duplicate quotes and normalize slashes") {
        const auto r1 = expandExtensionTemplate(
            "FFVideoSource(\"***\")",
            TemplateExpandOptions{.file_path = std::filesystem::path(L"E:/Videos/Live/clip 01.mkv")});
        REQUIRE(r1.expanded_text == "FFVideoSource(\"E:\\Videos\\Live\\clip 01.mkv\")");

        const auto r2 = expandExtensionTemplate(
            "FFVideoSource(\"[***]\")",
            TemplateExpandOptions{.file_path = media, .script_dir = same_dir});
        REQUIRE(r2.expanded_text == "FFVideoSource(\"clip 01.mkv\")");
    }

    SECTION("Relative [***] resolves against script_dir, unsaved script, and cross-drive") {
        const auto r_same = expandExtensionTemplate(
            "AVISource([***])", TemplateExpandOptions{.file_path = media, .script_dir = same_dir});
        REQUIRE(r_same.expanded_text == "AVISource(\"clip 01.mkv\")");

        // Lowercase drive letter in script_dir still matches uppercase drive in file_path
        const auto r_sub = expandExtensionTemplate(
            "AVISource([***])",
            TemplateExpandOptions{.file_path = media,
                                  .script_dir = std::filesystem::path(L"e:\\Videos")});
        REQUIRE(r_sub.expanded_text == "AVISource(\"Live\\clip 01.mkv\")");

        // Unsaved script -> filename only
        const auto r_unsaved = expandExtensionTemplate(
            "AVISource([***])", TemplateExpandOptions{.file_path = media, .script_dir = {}});
        REQUIRE(r_unsaved.expanded_text == "AVISource(\"clip 01.mkv\")");

        // Different drive -> falls back to full path
        const auto r_cross = expandExtensionTemplate(
            "AVISource([***])",
            TemplateExpandOptions{.file_path = media, .script_dir = other_drive});
        REQUIRE(r_cross.expanded_text == "AVISource(\"E:\\Videos\\Live\\clip 01.mkv\")");
        (void)parent_dir;
    }

    SECTION("AvsPmod sliders and comparison operators are never corrupted by >...< parser") {
        const std::string tmpl =
            "v = DirectShowSource(***)\n"
            "v = v.Tweak(hue=[<\"Hue\", -180.0, 180.0, 0.0 % 1.0>])\n"
            "v = (v.Width > 1280 && v.Height < 720) ? v : v.Spline36Resize(1280, 720)\n"
            "v = (v.FrameRate > 25.0 ? v : v.AssumeFPS(24.0)) # check < 30.0";
        const auto res = expandExtensionTemplate(tmpl, TemplateExpandOptions{.file_path = media});
        REQUIRE(res.expanded_text.find("[<\"Hue\", -180.0, 180.0, 0.0 % 1.0>]") !=
                std::string::npos);
        REQUIRE(res.expanded_text.find("v.Width > 1280 && v.Height < 720") != std::string::npos);
        REQUIRE(res.expanded_text.find("v.FrameRate > 25.0 ? v : v.AssumeFPS(24.0)") !=
                std::string::npos);
    }
}

TEST_CASE("expandExtensionTemplate resolves >pattern< extension replacement and globbing",
          "[engine][templates]") {
    const auto dir = std::filesystem::temp_directory_path() / "avsprism_ext_tmpl_glob_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    const auto d2v = dir / "Movie.d2v";
    const auto mp2_b = dir / "Movie Tc1 L2 2ch 48 192.mp2";
    const auto mp2_a = dir / "Movie Tc0 L2 2ch 48 192.mp2";
    const auto wav = dir / "Movie.wav";
    for (const auto& p : {d2v, mp2_b, mp2_a, wav}) {
        std::ofstream(p) << "stub";
    }

    SECTION("Glob >*Tc*.mp2< deterministically picks first sorted matching companion file") {
        const auto res = expandExtensionTemplate(
            "v = MPEG2Source(***)\na = NicMPASource(>*Tc*.mp2<)\nAudioDub(v, a)",
            TemplateExpandOptions{.file_path = d2v, .script_dir = dir});
        REQUIRE_FALSE(res.had_unmatched_glob);
        const auto expected_mp2 = mp2_a.u8string();
        const std::string mp2_str(reinterpret_cast<const char*>(expected_mp2.data()),
                                  expected_mp2.size());
        REQUIRE(res.expanded_text.find("NicMPASource(\"" + mp2_str + "\")") != std::string::npos);
    }

    SECTION("Relative >[*Tc*.mp2]< and [>*Tc*.mp2<] produce relative companion path") {
        const auto r1 = expandExtensionTemplate(
            "a = NicMPASource(>[*Tc*.mp2]<)",
            TemplateExpandOptions{.file_path = d2v, .script_dir = dir});
        REQUIRE_FALSE(r1.had_unmatched_glob);
        REQUIRE(r1.expanded_text == "a = NicMPASource(\"Movie Tc0 L2 2ch 48 192.mp2\")");

        const auto r2 = expandExtensionTemplate(
            "a = NicMPASource([>*Tc*.mp2<])",
            TemplateExpandOptions{.file_path = d2v, .script_dir = dir});
        REQUIRE_FALSE(r2.had_unmatched_glob);
        REQUIRE(r2.expanded_text == "a = NicMPASource(\"Movie Tc0 L2 2ch 48 192.mp2\")");
    }

    SECTION("Literal >.wav< replaces extension directly") {
        const auto res = expandExtensionTemplate(
            "a = WAVSource(>.wav<)", TemplateExpandOptions{.file_path = d2v, .script_dir = dir});
        REQUIRE_FALSE(res.had_unmatched_glob);
        const auto expected_wav = wav.u8string();
        const std::string wav_str(reinterpret_cast<const char*>(expected_wav.data()),
                                  expected_wav.size());
        REQUIRE(res.expanded_text == "a = WAVSource(\"" + wav_str + "\")");
    }

    SECTION("Unmatched wildcard glob flags had_unmatched_glob and stays syntactically quoted") {
        const auto res = expandExtensionTemplate(
            "a = NicAC3Source(>*T80*.ac3<)",
            TemplateExpandOptions{.file_path = d2v, .script_dir = dir});
        REQUIRE(res.had_unmatched_glob);
        REQUIRE(res.expanded_text.find("Movie*T80*.ac3\"") != std::string::npos);
    }

    std::filesystem::remove_all(dir);
}

TEST_CASE("insertTemplateIntoScript handles empty, trailing, middle, and inline insertions",
          "[engine][templates]") {
    // Empty or whitespace-only script -> clean replacement with trailing newline
    const auto r_empty = insertTemplateIntoScript("   \n\t ", 0, "AVISource(\"a.avi\")");
    REQUIRE(r_empty.updated_script == "AVISource(\"a.avi\")\n");
    REQUIRE(r_empty.new_caret_offset == r_empty.updated_script.size());

    // Appending after non-newline-terminated line adds newline separator
    const auto r_append = insertTemplateIntoScript("BlankClip()", 11, "AVISource(\"a.avi\")");
    REQUIRE(r_append.updated_script == "BlankClip()\nAVISource(\"a.avi\")\n");

    // Inline expression after "v = " inserts directly without forcing a newline
    const auto r_inline = insertTemplateIntoScript("v = ", 4, "AVISource(\"a.avi\")");
    REQUIRE(r_inline.updated_script == "v = AVISource(\"a.avi\")");
    REQUIRE(r_inline.new_caret_offset == r_inline.updated_script.size());

    // Inserting at start of an empty middle line preserves surrounding lines
    const std::string script = "# header\n\nSpline36Resize(1280, 720)\n";
    const auto r_mid = insertTemplateIntoScript(script, 9, "LWLibavVideoSource(\"clip.mkv\")");
    REQUIRE(r_mid.updated_script ==
            "# header\nLWLibavVideoSource(\"clip.mkv\")\nSpline36Resize(1280, 720)\n");
}

TEST_CASE("Template INI escaping round-trips backslashes, quotes, tabs, and newlines",
          "[engine][templates]") {
    const std::string original =
        "LoadPlugin(\"C:\\Plugins\\lsmash.dll\")\n\tLWLibavVideoSource(***)\n# AudioDub(v, a)";
    const std::string escaped = escapeTemplateForIni(original);
    REQUIRE(escaped.find('\n') == std::string::npos);
    REQUIRE(unescapeTemplateFromIni(escaped) == original);
}
