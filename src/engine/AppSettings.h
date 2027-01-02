#pragma once

#include "engine/ExtensionTemplates.h"
#include "engine/Keybindings.h"
#include "engine/ResizeCalculator.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace avsprism::engine {

enum class WheelFunction : std::uint8_t {
    Zoom = 0,
    FrameStep,
    FrameStepCtrlZoom,
};

enum class StartupZoom : std::uint8_t {
    Fit = 0,
    Percent100,
    RememberLast,
};

enum class PluginIsolationMode : std::uint8_t {
    InProcess = 0,
    OutOfProcess = 1,
};

enum class SnapshotBitDepth : std::uint8_t {
    Auto = 0,
    Bit8 = 1,
    Bit16 = 2,
};

[[nodiscard]] constexpr bool resolveSnapshot16Bit(SnapshotBitDepth pref,
                                                  int clip_bits_per_component) noexcept {
    switch (pref) {
        case SnapshotBitDepth::Bit8: return false;
        case SnapshotBitDepth::Bit16: return true;
        case SnapshotBitDepth::Auto:
        default: return clip_bits_per_component > 8;
    }
}

struct VideoSettings {
    bool update_while_dragging = true;
    bool focus_preview_on_refresh = false;
    bool refresh_on_preview_click = true;
    bool auto_refresh_on_edit = false;
    int auto_refresh_debounce_ms = 350;
    bool shared_timeline = true;
    bool shared_timeline_same_chars_only = true;
    WheelFunction mouse_wheel = WheelFunction::Zoom;
    StartupZoom startup_zoom = StartupZoom::Fit;
    double last_zoom_percent = 100.0;
    int default_yuv_matrix = 0;   // render::ColorMatrix enum value
    int default_color_range = 0;  // render::ColorRange enum value
    int default_hdr_output = 0;   // render::HdrOutputMode enum value
    int default_tone_map = 1;     // render::ToneMapMode enum value (1 = Bt2390)
    SnapshotBitDepth snapshot_bit_depth = SnapshotBitDepth::Auto;
    bool show_pixel_grid = true;
    bool show_alpha_checkerboard = false;
    int frame_cache_mb = 512;
    int prefetch_ahead = 8;
    int prefetch_behind = 2;
};

struct EditorSettings {
    bool dark_theme = true;
    bool vertical_split = true;  // Editor above, Video below by default
    std::string font_family;     // empty = auto-select Cascadia Code / JetBrains Mono
    double font_size_pt = 10.5;
    int tab_width = 4;
    bool indent_with_spaces = true;
    bool word_wrap = false;
    bool show_line_numbers = true;
    bool highlight_current_line = true;
    bool show_whitespace = false;
    bool auto_reload_external_changes = true;
};

struct AutocompleteSettings {
    bool enabled = true;
    int min_prefix_chars = 2;
    bool show_calltips = true;
    bool insert_parens = true;
    bool accept_on_tab = true;
    bool accept_on_enter = true;
};

struct SliderSettings {
    bool update_while_dragging = true;
    int compile_debounce_ms = 40;
    bool auto_open_drawer = false;
};

struct PathsSettings {
    std::filesystem::path avisynth_dll_path;
    std::vector<std::filesystem::path> autoload_dirs;
    std::filesystem::path filter_db_path;
    std::filesystem::path quick_save_dir;
    bool restore_session_on_startup = true;
    int autosave_interval_sec = 30;
    PluginIsolationMode plugin_isolation = PluginIsolationMode::InProcess;
    bool auto_respawn_worker = true;
};

struct UpdateSettings {
    bool auto_check_on_startup = true;
    std::string skipped_version;
};

struct PreservedIniEntry {
    std::string section;
    std::string key;
    std::string raw_value;
};

struct AppSettings {
    VideoSettings video;
    EditorSettings editor;
    AutocompleteSettings autocomplete;
    SliderSettings sliders;
    PathsSettings paths;
    UpdateSettings updates;
    ResizeCalcConfig resize_calc;
    ExtensionTemplateSet extension_templates = ExtensionTemplateSet::defaults();
    KeybindingMap keybindings;
    std::vector<PreservedIniEntry> preserved_unknown_ini;

    [[nodiscard]] static std::filesystem::path defaultSettingsPath();
    [[nodiscard]] static AppSettings loadOrDefault(const std::filesystem::path& path);
    [[nodiscard]] static std::expected<AppSettings, std::string> load(
        const std::filesystem::path& path);
    [[nodiscard]] static std::expected<void, std::string> save(const std::filesystem::path& path,
                                                               const AppSettings& settings);
};

}  // namespace avsprism::engine
