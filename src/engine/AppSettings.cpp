#include "engine/AppSettings.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::engine {

namespace {

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::filesystem::path utf8ToPath(std::string_view s) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string trim(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

bool parseBool(std::string_view s, bool fallback) noexcept {
    if (s == "1" || s == "true" || s == "yes") return true;
    if (s == "0" || s == "false" || s == "no") return false;
    return fallback;
}

int parseInt(std::string_view s, int fallback, int lo, int hi) noexcept {
    int v = fallback;
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{}) return fallback;
    return std::clamp(v, lo, hi);
}

double parseDouble(std::string_view s, double fallback, double lo, double hi) noexcept {
    try {
        const double v = std::stod(std::string(s));
        return std::clamp(v, lo, hi);
    } catch (...) {
        return fallback;
    }
}

bool isKnownSection(std::string_view sec) noexcept {
    return sec == "video" || sec == "editor" || sec == "autocomplete" || sec == "sliders" ||
           sec == "paths" || sec == "updates" || sec == "resize_calc" ||
           sec == "extension_templates" || sec == "keybindings";
}

}  // namespace

std::filesystem::path AppSettings::defaultSettingsPath() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return std::filesystem::path(buf) / "AvsPrism" / "settings.ini";
    }
#endif
    return std::filesystem::temp_directory_path() / "AvsPrism" / "settings.ini";
}

AppSettings AppSettings::loadOrDefault(const std::filesystem::path& path) {
    auto res = load(path);
    return res.has_value() ? *res : AppSettings{};
}

std::expected<void, std::string> AppSettings::save(const std::filesystem::path& path,
                                                   const AppSettings& s) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    std::vector<PreservedIniEntry> unknown = s.preserved_unknown_ini;
    if (std::filesystem::exists(path, ec) && !ec) {
        if (const auto on_disk = load(path); on_disk.has_value()) {
            for (const auto& entry : on_disk->preserved_unknown_ini) {
                const bool already = std::any_of(
                    unknown.begin(), unknown.end(), [&](const PreservedIniEntry& existing) {
                        return existing.section == entry.section && existing.key == entry.key;
                    });
                if (!already) {
                    unknown.push_back(entry);
                }
            }
        }
    }

    auto writeUnknownForSection = [&unknown](std::ostream& out_stream, std::string_view sec) {
        for (const auto& entry : unknown) {
            if (entry.section == sec) {
                out_stream << entry.key << '=' << entry.raw_value << '\n';
            }
        }
    };

    auto tmp_path = path;
    tmp_path += ".tmp";

    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out) {
            return std::unexpected("Failed to open temporary settings file for writing");
        }
        out << "# AvsPrism Configuration (UTF-8)\n\n";

        out << "[video]\n";
        out << "update_while_dragging=" << (s.video.update_while_dragging ? 1 : 0) << '\n';
        out << "focus_preview_on_refresh=" << (s.video.focus_preview_on_refresh ? 1 : 0) << '\n';
        out << "refresh_on_preview_click=" << (s.video.refresh_on_preview_click ? 1 : 0) << '\n';
        out << "auto_refresh_on_edit=" << (s.video.auto_refresh_on_edit ? 1 : 0) << '\n';
        out << "auto_refresh_debounce_ms=" << s.video.auto_refresh_debounce_ms << '\n';
        out << "shared_timeline=" << (s.video.shared_timeline ? 1 : 0) << '\n';
        out << "shared_timeline_same_chars_only="
            << (s.video.shared_timeline_same_chars_only ? 1 : 0) << '\n';
        out << "mouse_wheel=" << static_cast<int>(s.video.mouse_wheel) << '\n';
        out << "startup_zoom=" << static_cast<int>(s.video.startup_zoom) << '\n';
        out << std::fixed << std::setprecision(2)
            << "last_zoom_percent=" << s.video.last_zoom_percent << '\n';
        out << "default_yuv_matrix=" << s.video.default_yuv_matrix << '\n';
        out << "default_color_range=" << s.video.default_color_range << '\n';
        out << "default_hdr_output=" << s.video.default_hdr_output << '\n';
        out << "default_tone_map=" << s.video.default_tone_map << '\n';
        out << "snapshot_bit_depth=" << static_cast<int>(s.video.snapshot_bit_depth) << '\n';
        out << "show_pixel_grid=" << (s.video.show_pixel_grid ? 1 : 0) << '\n';
        out << "show_alpha_checkerboard=" << (s.video.show_alpha_checkerboard ? 1 : 0) << '\n';
        out << "frame_cache_mb=" << s.video.frame_cache_mb << '\n';
        out << "prefetch_ahead=" << s.video.prefetch_ahead << '\n';
        out << "prefetch_behind=" << s.video.prefetch_behind << '\n';
        writeUnknownForSection(out, "video");

        out << "\n[editor]\n";
        out << "dark_theme=" << (s.editor.dark_theme ? 1 : 0) << '\n';
        out << "vertical_split=" << (s.editor.vertical_split ? 1 : 0) << '\n';
        out << "font_family=" << s.editor.font_family << '\n';
        out << std::fixed << std::setprecision(1) << "font_size_pt=" << s.editor.font_size_pt
            << '\n';
        out << "tab_width=" << s.editor.tab_width << '\n';
        out << "indent_with_spaces=" << (s.editor.indent_with_spaces ? 1 : 0) << '\n';
        out << "word_wrap=" << (s.editor.word_wrap ? 1 : 0) << '\n';
        out << "show_line_numbers=" << (s.editor.show_line_numbers ? 1 : 0) << '\n';
        out << "highlight_current_line=" << (s.editor.highlight_current_line ? 1 : 0) << '\n';
        out << "show_whitespace=" << (s.editor.show_whitespace ? 1 : 0) << '\n';
        out << "auto_reload_external_changes=" << (s.editor.auto_reload_external_changes ? 1 : 0)
            << '\n';
        writeUnknownForSection(out, "editor");

        out << "\n[autocomplete]\n";
        out << "enabled=" << (s.autocomplete.enabled ? 1 : 0) << '\n';
        out << "min_prefix_chars=" << s.autocomplete.min_prefix_chars << '\n';
        out << "show_calltips=" << (s.autocomplete.show_calltips ? 1 : 0) << '\n';
        out << "insert_parens=" << (s.autocomplete.insert_parens ? 1 : 0) << '\n';
        out << "accept_on_tab=" << (s.autocomplete.accept_on_tab ? 1 : 0) << '\n';
        out << "accept_on_enter=" << (s.autocomplete.accept_on_enter ? 1 : 0) << '\n';
        writeUnknownForSection(out, "autocomplete");

        out << "\n[sliders]\n";
        out << "update_while_dragging=" << (s.sliders.update_while_dragging ? 1 : 0) << '\n';
        out << "compile_debounce_ms=" << s.sliders.compile_debounce_ms << '\n';
        out << "auto_open_drawer=" << (s.sliders.auto_open_drawer ? 1 : 0) << '\n';
        writeUnknownForSection(out, "sliders");

        out << "\n[paths]\n";
        out << "avisynth_dll_path=" << pathToUtf8(s.paths.avisynth_dll_path) << '\n';
        out << "filter_db_path=" << pathToUtf8(s.paths.filter_db_path) << '\n';
        out << "quick_save_dir=" << pathToUtf8(s.paths.quick_save_dir) << '\n';
        out << "restore_session_on_startup=" << (s.paths.restore_session_on_startup ? 1 : 0)
            << '\n';
        out << "autosave_interval_sec=" << s.paths.autosave_interval_sec << '\n';
        out << "plugin_isolation="
            << (s.paths.plugin_isolation == PluginIsolationMode::OutOfProcess ? "out_of_process"
                                                                              : "in_process")
            << '\n';
        out << "auto_respawn_worker=" << (s.paths.auto_respawn_worker ? 1 : 0) << '\n';
        for (const auto& dir : s.paths.autoload_dirs) {
            out << "autoload_dir=" << pathToUtf8(dir) << '\n';
        }
        writeUnknownForSection(out, "paths");

        out << "\n[updates]\n";
        out << "auto_check_on_startup=" << (s.updates.auto_check_on_startup ? 1 : 0) << '\n';
        out << "skipped_version=" << s.updates.skipped_version << '\n';
        writeUnknownForSection(out, "updates");

        out << "\n[resize_calc]\n";
        out << "target_par_num=" << s.resize_calc.target_par_num << '\n';
        out << "target_par_den=" << s.resize_calc.target_par_den << '\n';
        out << "block_w=" << s.resize_calc.block_w << '\n';
        out << "block_h=" << s.resize_calc.block_h << '\n';
        out << "min_percent=" << s.resize_calc.min_percent << '\n';
        out << "max_percent=" << s.resize_calc.max_percent << '\n';
        out << std::fixed << std::setprecision(2)
            << "max_ar_error_pct=" << s.resize_calc.max_ar_error_pct << '\n';
        out << "resize_template=" << s.resize_calc.resize_template << '\n';
        writeUnknownForSection(out, "resize_calc");

        out << "\n[extension_templates]\n";
        out << "customized=" << (s.extension_templates.customized ? 1 : 0) << '\n';
        if (s.extension_templates.customized) {
            for (const auto& entry : s.extension_templates.entries) {
                out << "ext." << entry.extension << '=' << escapeTemplateForIni(entry.tmpl) << '\n';
            }
        }
        writeUnknownForSection(out, "extension_templates");

        const bool has_unknown_kb =
            std::any_of(unknown.begin(), unknown.end(),
                        [](const PreservedIniEntry& e) { return e.section == "keybindings"; });
        if (!s.keybindings.overrides().empty() || has_unknown_kb) {
            out << "\n[keybindings]\n";
            for (const auto& [action_key, chord_text] : s.keybindings.overrides()) {
                out << action_key << '=' << (chord_text.empty() ? "none" : chord_text) << '\n';
            }
            writeUnknownForSection(out, "keybindings");
        }

        std::vector<std::string> extra_sections;
        for (const auto& entry : unknown) {
            if (!isKnownSection(entry.section) &&
                std::find(extra_sections.begin(), extra_sections.end(), entry.section) ==
                    extra_sections.end()) {
                extra_sections.push_back(entry.section);
            }
        }
        for (const auto& sec : extra_sections) {
            out << "\n[" << sec << "]\n";
            writeUnknownForSection(out, sec);
        }

        out.flush();
        if (!out) {
            return std::unexpected("Failed while flushing settings file");
        }
    }

#ifdef _WIN32
    if (!MoveFileExW(tmp_path.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return std::unexpected("Atomic MoveFileExW replace failed for settings file");
    }
#else
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        return std::unexpected("Failed to atomically replace settings file");
    }
#endif
    return {};
}

std::expected<AppSettings, std::string> AppSettings::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected("Settings file not found");
    }

    AppSettings s;
    bool loaded_custom_templates = false;
    std::string section;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') {
            continue;
        }
        if (t.front() == '[' && t.back() == ']') {
            section = trim(std::string_view(t).substr(1, t.size() - 2));
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = trim(std::string_view(line).substr(0, eq));
        const std::string raw_val = line.substr(eq + 1);
        const std::string val = trim(raw_val);

        auto recordUnknown = [&]() {
            if (!section.empty() && !key.empty()) {
                s.preserved_unknown_ini.push_back(PreservedIniEntry{section, key, raw_val});
            }
        };

        if (section == "video") {
            if (key == "update_while_dragging") s.video.update_while_dragging = parseBool(val, true);
            else if (key == "focus_preview_on_refresh") s.video.focus_preview_on_refresh = parseBool(val, false);
            else if (key == "refresh_on_preview_click") s.video.refresh_on_preview_click = parseBool(val, true);
            else if (key == "auto_refresh_on_edit") s.video.auto_refresh_on_edit = parseBool(val, false);
            else if (key == "auto_refresh_debounce_ms") s.video.auto_refresh_debounce_ms = parseInt(val, 350, 50, 5000);
            else if (key == "shared_timeline") s.video.shared_timeline = parseBool(val, true);
            else if (key == "shared_timeline_same_chars_only") s.video.shared_timeline_same_chars_only = parseBool(val, true);
            else if (key == "mouse_wheel") s.video.mouse_wheel = static_cast<WheelFunction>(parseInt(val, 0, 0, 2));
            else if (key == "startup_zoom") s.video.startup_zoom = static_cast<StartupZoom>(parseInt(val, 0, 0, 2));
            else if (key == "last_zoom_percent") s.video.last_zoom_percent = parseDouble(val, 100.0, 10.0, 3200.0);
            else if (key == "default_yuv_matrix") s.video.default_yuv_matrix = parseInt(val, 0, 0, 7);
            else if (key == "default_color_range") s.video.default_color_range = parseInt(val, 0, 0, 2);
            else if (key == "default_hdr_output") s.video.default_hdr_output = parseInt(val, 0, 0, 2);
            else if (key == "default_tone_map") s.video.default_tone_map = parseInt(val, 1, 0, 3);
            else if (key == "snapshot_bit_depth") s.video.snapshot_bit_depth = static_cast<SnapshotBitDepth>(parseInt(val, 0, 0, 2));
            else if (key == "show_pixel_grid") s.video.show_pixel_grid = parseBool(val, true);
            else if (key == "show_alpha_checkerboard") s.video.show_alpha_checkerboard = parseBool(val, false);
            else if (key == "frame_cache_mb") s.video.frame_cache_mb = parseInt(val, 512, 64, 8192);
            else if (key == "prefetch_ahead") s.video.prefetch_ahead = parseInt(val, 8, 0, 64);
            else if (key == "prefetch_behind") s.video.prefetch_behind = parseInt(val, 2, 0, 32);
            else recordUnknown();
        } else if (section == "editor") {
            if (key == "dark_theme") s.editor.dark_theme = parseBool(val, true);
            else if (key == "vertical_split") s.editor.vertical_split = parseBool(val, true);
            else if (key == "font_family") s.editor.font_family = val;
            else if (key == "font_size_pt") s.editor.font_size_pt = parseDouble(val, 10.5, 7.0, 28.0);
            else if (key == "tab_width") s.editor.tab_width = parseInt(val, 4, 1, 16);
            else if (key == "indent_with_spaces") s.editor.indent_with_spaces = parseBool(val, true);
            else if (key == "word_wrap") s.editor.word_wrap = parseBool(val, false);
            else if (key == "show_line_numbers") s.editor.show_line_numbers = parseBool(val, true);
            else if (key == "highlight_current_line") s.editor.highlight_current_line = parseBool(val, true);
            else if (key == "show_whitespace") s.editor.show_whitespace = parseBool(val, false);
            else if (key == "auto_reload_external_changes") s.editor.auto_reload_external_changes = parseBool(val, true);
            else recordUnknown();
        } else if (section == "autocomplete") {
            if (key == "enabled") s.autocomplete.enabled = parseBool(val, true);
            else if (key == "min_prefix_chars") s.autocomplete.min_prefix_chars = parseInt(val, 2, 1, 8);
            else if (key == "show_calltips") s.autocomplete.show_calltips = parseBool(val, true);
            else if (key == "insert_parens") s.autocomplete.insert_parens = parseBool(val, true);
            else if (key == "accept_on_tab") s.autocomplete.accept_on_tab = parseBool(val, true);
            else if (key == "accept_on_enter") s.autocomplete.accept_on_enter = parseBool(val, true);
            else recordUnknown();
        } else if (section == "sliders") {
            if (key == "update_while_dragging") s.sliders.update_while_dragging = parseBool(val, true);
            else if (key == "compile_debounce_ms") s.sliders.compile_debounce_ms = parseInt(val, 40, 10, 1000);
            else if (key == "auto_open_drawer") s.sliders.auto_open_drawer = parseBool(val, false);
            else recordUnknown();
        } else if (section == "paths") {
            if (key == "avisynth_dll_path") {
                if (!val.empty()) s.paths.avisynth_dll_path = utf8ToPath(val);
            } else if (key == "filter_db_path") {
                if (!val.empty()) s.paths.filter_db_path = utf8ToPath(val);
            } else if (key == "quick_save_dir") {
                if (!val.empty()) s.paths.quick_save_dir = utf8ToPath(val);
            } else if (key == "restore_session_on_startup") {
                s.paths.restore_session_on_startup = parseBool(val, true);
            } else if (key == "autosave_interval_sec") {
                s.paths.autosave_interval_sec = parseInt(val, 30, 5, 600);
            } else if (key == "plugin_isolation") {
                s.paths.plugin_isolation =
                    (val == "out_of_process" || val == "1") ? PluginIsolationMode::OutOfProcess
                                                            : PluginIsolationMode::InProcess;
            } else if (key == "auto_respawn_worker") {
                s.paths.auto_respawn_worker = parseBool(val, true);
            } else if (key == "autoload_dir") {
                if (!val.empty()) s.paths.autoload_dirs.push_back(utf8ToPath(val));
            } else {
                recordUnknown();
            }
        } else if (section == "updates") {
            if (key == "auto_check_on_startup") s.updates.auto_check_on_startup = parseBool(val, true);
            else if (key == "skipped_version") s.updates.skipped_version = val;
            else recordUnknown();
        } else if (section == "resize_calc") {
            if (key == "target_par_num") s.resize_calc.target_par_num = parseInt(val, 1, 1, 10000);
            else if (key == "target_par_den") s.resize_calc.target_par_den = parseInt(val, 1, 1, 10000);
            else if (key == "block_w") s.resize_calc.block_w = parseInt(val, 16, 1, 256);
            else if (key == "block_h") s.resize_calc.block_h = parseInt(val, 16, 1, 256);
            else if (key == "min_percent") s.resize_calc.min_percent = parseInt(val, 25, 1, 1000);
            else if (key == "max_percent") s.resize_calc.max_percent = parseInt(val, 200, 1, 1000);
            else if (key == "max_ar_error_pct") s.resize_calc.max_ar_error_pct = parseDouble(val, 0.3, 0.0, 50.0);
            else if (key == "resize_template") {
                if (!val.empty()) s.resize_calc.resize_template = val;
            } else recordUnknown();
        } else if (section == "extension_templates") {
            if (key == "customized") {
                if (parseBool(val, false)) {
                    if (!loaded_custom_templates) {
                        loaded_custom_templates = true;
                        s.extension_templates.entries.clear();
                    }
                    s.extension_templates.customized = true;
                }
            } else if (key.size() > 4 && key.compare(0, 4, "ext.") == 0) {
                if (!loaded_custom_templates) {
                    loaded_custom_templates = true;
                    s.extension_templates.entries.clear();
                    s.extension_templates.customized = true;
                }
                const std::string ext = key.substr(4);
                (void)s.extension_templates.setTemplate(ext, unescapeTemplateFromIni(raw_val));
            } else {
                recordUnknown();
            }
        } else if (section == "keybindings") {
            if (!s.keybindings.setOverrideFromIni(key, val)) {
                recordUnknown();
            }
        } else {
            recordUnknown();
        }
    }
    return s;
}

bool isKnownSection(std::string_view sec) noexcept {
    return sec == "video" || sec == "editor" || sec == "autocomplete" || sec == "sliders" ||
           sec == "paths" || sec == "updates" || sec == "resize_calc" ||
           sec == "extension_templates" || sec == "keybindings";
}

}  // namespace avsprism::engine
