#include "engine/AppSettings.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace avsprism::engine;

TEST_CASE("AppSettings atomically persists and reloads all video, editor, path, and update options",
          "[engine][settings]") {
    const auto dir = std::filesystem::temp_directory_path() / "avsprism_settings_test";
    std::filesystem::remove_all(dir);
    const auto path = dir / "settings.ini";

    AppSettings out;
    out.video.update_while_dragging = false;
    out.video.focus_preview_on_refresh = true;
    out.video.refresh_on_preview_click = false;
    out.video.auto_refresh_on_edit = true;
    out.video.auto_refresh_debounce_ms = 500;
    out.video.shared_timeline = true;
    out.video.shared_timeline_same_chars_only = false;
    out.video.mouse_wheel = WheelFunction::FrameStep;
    out.video.startup_zoom = StartupZoom::RememberLast;
    out.video.last_zoom_percent = 150.0;
    out.video.default_yuv_matrix = 2;
    out.video.default_color_range = 1;
    out.video.default_hdr_output = 1;
    out.video.default_tone_map = 2;
    out.video.snapshot_bit_depth = SnapshotBitDepth::Bit16;
    out.video.frame_cache_mb = 1024;
    out.video.prefetch_ahead = 12;
    out.video.prefetch_behind = 4;

    out.editor.dark_theme = false;
    out.editor.vertical_split = false;
    out.editor.font_family = "Cascadia Code";
    out.editor.font_size_pt = 12.0;
    out.editor.tab_width = 2;
    out.editor.word_wrap = true;
    out.editor.show_whitespace = true;
    out.editor.auto_reload_external_changes = false;

    out.autocomplete.min_prefix_chars = 3;
    out.autocomplete.insert_parens = false;

    out.sliders.update_while_dragging = false;
    out.sliders.compile_debounce_ms = 90;
    out.sliders.auto_open_drawer = true;

    out.paths.avisynth_dll_path = L"C:\\Custom\\AviSynth.dll";
    out.paths.autoload_dirs = {L"D:\\Plugins\\A", L"D:\\Plugins\\B"};
    out.paths.quick_save_dir = L"D:\\Snapshots";
    out.paths.restore_session_on_startup = false;
    out.paths.autosave_interval_sec = 45;
    out.paths.plugin_isolation = PluginIsolationMode::OutOfProcess;
    out.paths.auto_respawn_worker = false;

    out.updates.auto_check_on_startup = false;
    out.updates.skipped_version = "0.2.0";

    REQUIRE(AppSettings::save(path, out).has_value());
    auto loaded = AppSettings::load(path);
    REQUIRE(loaded.has_value());

    REQUIRE_FALSE(loaded->video.update_while_dragging);
    REQUIRE(loaded->video.focus_preview_on_refresh);
    REQUIRE_FALSE(loaded->video.refresh_on_preview_click);
    REQUIRE(loaded->video.auto_refresh_on_edit);
    REQUIRE(loaded->video.auto_refresh_debounce_ms == 500);
    REQUIRE_FALSE(loaded->video.shared_timeline_same_chars_only);
    REQUIRE(loaded->video.mouse_wheel == WheelFunction::FrameStep);
    REQUIRE(loaded->video.startup_zoom == StartupZoom::RememberLast);
    REQUIRE(loaded->video.last_zoom_percent == Catch::Approx(150.0));
    REQUIRE(loaded->video.default_yuv_matrix == 2);
    REQUIRE(loaded->video.default_hdr_output == 1);
    REQUIRE(loaded->video.snapshot_bit_depth == SnapshotBitDepth::Bit16);
    REQUIRE(loaded->video.frame_cache_mb == 1024);
    REQUIRE(loaded->video.prefetch_ahead == 12);

    REQUIRE_FALSE(loaded->editor.dark_theme);
    REQUIRE_FALSE(loaded->editor.vertical_split);
    REQUIRE(loaded->editor.font_family == "Cascadia Code");
    REQUIRE(loaded->editor.font_size_pt == Catch::Approx(12.0));
    REQUIRE(loaded->editor.tab_width == 2);
    REQUIRE(loaded->editor.word_wrap);
    REQUIRE(loaded->editor.show_whitespace);
    REQUIRE_FALSE(loaded->editor.auto_reload_external_changes);

    REQUIRE(loaded->autocomplete.min_prefix_chars == 3);
    REQUIRE_FALSE(loaded->autocomplete.insert_parens);
    REQUIRE_FALSE(loaded->sliders.update_while_dragging);
    REQUIRE(loaded->sliders.compile_debounce_ms == 90);
    REQUIRE(loaded->sliders.auto_open_drawer);

    REQUIRE(loaded->paths.avisynth_dll_path == out.paths.avisynth_dll_path);
    REQUIRE(loaded->paths.autoload_dirs.size() == 2);
    REQUIRE(loaded->paths.quick_save_dir == out.paths.quick_save_dir);
    REQUIRE_FALSE(loaded->paths.restore_session_on_startup);
    REQUIRE(loaded->paths.autosave_interval_sec == 45);
    REQUIRE(loaded->paths.plugin_isolation == PluginIsolationMode::OutOfProcess);
    REQUIRE_FALSE(loaded->paths.auto_respawn_worker);
    REQUIRE_FALSE(loaded->updates.auto_check_on_startup);
    REQUIRE(loaded->updates.skipped_version == "0.2.0");

    // Verify remaining toggles, enum variants, and atomic overwrite with no leftover .tmp
    out.video.mouse_wheel = WheelFunction::FrameStepCtrlZoom;
    out.video.startup_zoom = StartupZoom::Percent100;
    out.video.snapshot_bit_depth = SnapshotBitDepth::Bit8;
    out.video.show_pixel_grid = false;
    out.video.show_alpha_checkerboard = true;
    out.editor.indent_with_spaces = false;
    out.editor.show_line_numbers = false;
    out.editor.highlight_current_line = false;
    out.autocomplete.enabled = false;
    out.autocomplete.show_calltips = false;
    out.autocomplete.accept_on_tab = false;
    out.autocomplete.accept_on_enter = false;
    out.paths.filter_db_path = L"C:\\AvsPmod\\filterdb.dat";
    REQUIRE(AppSettings::save(path, out).has_value());
    REQUIRE_FALSE(std::filesystem::exists(path.wstring() + L".tmp"));

    auto reloaded = AppSettings::load(path);
    REQUIRE(reloaded.has_value());
    REQUIRE(reloaded->video.mouse_wheel == WheelFunction::FrameStepCtrlZoom);
    REQUIRE(reloaded->video.startup_zoom == StartupZoom::Percent100);
    REQUIRE(reloaded->video.snapshot_bit_depth == SnapshotBitDepth::Bit8);
    REQUIRE_FALSE(reloaded->video.show_pixel_grid);
    REQUIRE(reloaded->video.show_alpha_checkerboard);
    REQUIRE_FALSE(reloaded->editor.indent_with_spaces);
    REQUIRE_FALSE(reloaded->editor.show_line_numbers);
    REQUIRE_FALSE(reloaded->editor.highlight_current_line);
    REQUIRE_FALSE(reloaded->autocomplete.enabled);
    REQUIRE_FALSE(reloaded->autocomplete.show_calltips);
    REQUIRE_FALSE(reloaded->autocomplete.accept_on_tab);
    REQUIRE_FALSE(reloaded->autocomplete.accept_on_enter);
    REQUIRE(reloaded->paths.filter_db_path == out.paths.filter_db_path);

    // Missing and malformed files fall back cleanly to defaults
    const auto missing = dir / "nonexistent.ini";
    REQUIRE_FALSE(AppSettings::load(missing).has_value());
    const AppSettings def = AppSettings::loadOrDefault(missing);
    REQUIRE(def.video.update_while_dragging);
    REQUIRE(def.video.refresh_on_preview_click);
    REQUIRE(def.video.shared_timeline);
    REQUIRE(def.video.snapshot_bit_depth == SnapshotBitDepth::Auto);
    REQUIRE(def.editor.dark_theme);
    REQUIRE(def.editor.vertical_split);
    REQUIRE(def.paths.plugin_isolation == PluginIsolationMode::InProcess);
    REQUIRE(def.paths.auto_respawn_worker);
    REQUIRE_FALSE(def.extension_templates.customized);
    REQUIRE(def.extension_templates.findForExtension("mkv") != nullptr);

    // Custom multi-line extension templates (including deletions & backslashes) round-trip losslessly
    AppSettings tmpl_out;
    REQUIRE(tmpl_out.extension_templates.setTemplate(
        "mkv", "LoadPlugin(\"C:\\Avs\\lsmash.dll\")\nLWLibavVideoSource(***)"));
    REQUIRE(tmpl_out.extension_templates.setTemplate("hevc", "FFVideoSource([***])"));
    REQUIRE(tmpl_out.extension_templates.removeExtension("flv"));
    REQUIRE(AppSettings::save(path, tmpl_out).has_value());

    const auto tmpl_loaded = AppSettings::load(path);
    REQUIRE(tmpl_loaded.has_value());
    REQUIRE(tmpl_loaded->extension_templates.customized);
    REQUIRE(tmpl_loaded->extension_templates.findForExtension("mkv") != nullptr);
    REQUIRE(tmpl_loaded->extension_templates.findForExtension("mkv")->tmpl ==
            "LoadPlugin(\"C:\\Avs\\lsmash.dll\")\nLWLibavVideoSource(***)");
    REQUIRE(tmpl_loaded->extension_templates.findForExtension("hevc") != nullptr);
    REQUIRE(tmpl_loaded->extension_templates.findForExtension("hevc")->tmpl ==
            "FFVideoSource([***])");
    REQUIRE(tmpl_loaded->extension_templates.findForExtension("flv") == nullptr);

    // Custom keybindings & explicit unbinds round-trip cleanly through [keybindings]
    AppSettings kb_out;
    kb_out.keybindings.setBinding(ActionId::FileReload, {kModNone, vk::F9});
    kb_out.keybindings.setBinding(ActionId::ViewToggleTheme, {kModCtrl | kModAlt, 'D'});
    kb_out.keybindings.clearBinding(ActionId::VideoToggleBookmark);
    REQUIRE(AppSettings::save(path, kb_out).has_value());

    const auto kb_loaded = AppSettings::load(path);
    REQUIRE(kb_loaded.has_value());
    REQUIRE(kb_loaded->keybindings.customizedCount() == 3);
    REQUIRE(kb_loaded->keybindings.displayString(ActionId::FileReload) == "F9");
    REQUIRE(kb_loaded->keybindings.displayString(ActionId::ViewToggleTheme) == "Ctrl+Alt+D");
    REQUIRE(kb_loaded->keybindings.effectiveChords(ActionId::VideoToggleBookmark).empty());

    std::filesystem::remove_all(dir);
}

TEST_CASE("AppSettings preserves unknown future INI sections/keys and handles reordered templates",
          "[engine][settings]") {
    const auto dir = std::filesystem::temp_directory_path() / "avsprism_settings_forward_compat";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto path = dir / "settings.ini";

    // Write a settings.ini simulating a newer AvsPrism version with extra sections/keys
    // and ext.* appearing before customized=1
    {
        std::ofstream raw(path, std::ios::binary | std::ios::trunc);
        raw << "[video]\n"
            << "last_zoom_percent=125.00\n"
            << "future_video_flag=42\n"
            << "\n[paths]\n"
            << "avisynth_dll_path=\n"
            << "future_cache_dir=D:\\FutureCache\n"
            << "\n[extension_templates]\n"
            << "ext.mkv=LWLibavVideoSource(***)\n"
            << "customized=1\n"
            << "future_template_opt=preserve_comments\n"
            << "\n[keybindings]\n"
            << "file.reload=F9\n"
            << "future.batch_run=Ctrl+Shift+B\n"
            << "\n[batch_queue]\n"
            << "max_workers=4\n"
            << "\n[hdr_lut]\n"
            << "cube_path=C:\\LUTs\\rec2020.cube\n";
    }

    const auto loaded = AppSettings::load(path);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->extension_templates.customized);
    REQUIRE(loaded->extension_templates.findForExtension("mkv") != nullptr);
    REQUIRE(loaded->extension_templates.findForExtension("mkv")->tmpl == "LWLibavVideoSource(***)");
    REQUIRE(loaded->keybindings.displayString(ActionId::FileReload) == "F9");
    REQUIRE(loaded->preserved_unknown_ini.size() == 6);

    // Saving loaded settings preserves all unknown sections/keys and does not duplicate empty known keys
    REQUIRE(AppSettings::save(path, *loaded).has_value());

    // Even saving a fresh default AppSettings onto disk preserves unknown future sections/keys
    AppSettings fresh;
    fresh.video.last_zoom_percent = 200.0;
    REQUIRE(AppSettings::save(path, fresh).has_value());

    const auto after_fresh = AppSettings::load(path);
    REQUIRE(after_fresh.has_value());
    REQUIRE(after_fresh->video.last_zoom_percent == Catch::Approx(200.0));
    REQUIRE(after_fresh->preserved_unknown_ini.size() == 6);

    std::string text;
    {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        text = ss.str();
    }
    REQUIRE(text.find("future_video_flag=42") != std::string::npos);
    REQUIRE(text.find("future_cache_dir=D:\\FutureCache") != std::string::npos);
    REQUIRE(text.find("future_template_opt=preserve_comments") != std::string::npos);
    REQUIRE(text.find("future.batch_run=Ctrl+Shift+B") != std::string::npos);
    REQUIRE(text.find("[batch_queue]\nmax_workers=4") != std::string::npos);
    REQUIRE(text.find("[hdr_lut]\ncube_path=C:\\LUTs\\rec2020.cube") != std::string::npos);

    // Ensure empty known key avisynth_dll_path= appears exactly once (not duplicated into unknown)
    const auto first_avs = text.find("avisynth_dll_path=");
    REQUIRE(first_avs != std::string::npos);
    REQUIRE(text.find("avisynth_dll_path=", first_avs + 1) == std::string::npos);

    std::filesystem::remove_all(dir);
}

TEST_CASE("resolveSnapshot16Bit maps Auto, Bit8, and Bit16 across clip bit depths",
          "[engine][settings]") {
    REQUIRE_FALSE(resolveSnapshot16Bit(SnapshotBitDepth::Auto, 8));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Auto, 10));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Auto, 12));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Auto, 14));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Auto, 16));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Auto, 32));

    REQUIRE_FALSE(resolveSnapshot16Bit(SnapshotBitDepth::Bit8, 8));
    REQUIRE_FALSE(resolveSnapshot16Bit(SnapshotBitDepth::Bit8, 10));
    REQUIRE_FALSE(resolveSnapshot16Bit(SnapshotBitDepth::Bit8, 16));
    REQUIRE_FALSE(resolveSnapshot16Bit(SnapshotBitDepth::Bit8, 32));

    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Bit16, 8));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Bit16, 10));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Bit16, 16));
    REQUIRE(resolveSnapshot16Bit(SnapshotBitDepth::Bit16, 32));
}
