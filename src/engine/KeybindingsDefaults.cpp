#include "engine/Keybindings.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace avsprism::engine {

namespace {

constexpr std::array<ActionMetadata, 76> kActions = {{
    // File & Tabs
    {ActionId::FileNewTab, "file.new_tab", "New Script", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModCtrl, 'N'}, {}},
    {ActionId::FileOpen, "file.open", "Open Script...", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModCtrl, 'O'}, {}},
    {ActionId::FileSave, "file.save", "Save Script", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModCtrl, 'S'}, {}},
    {ActionId::FileSaveAs, "file.save_as", "Save Script As...", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModCtrl | kModShift, 'S'}, {}},
    {ActionId::FileCloseTab, "file.close_tab", "Close Tab", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModCtrl, 'W'}, {kModCtrl, vk::F4}},
    {ActionId::FileNextTab, "file.next_tab", "Next Tab", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModCtrl, vk::Tab}, {kModCtrl, vk::PageDown}},
    {ActionId::FilePrevTab, "file.prev_tab", "Previous Tab", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModCtrl | kModShift, vk::Tab}, {kModCtrl, vk::PageUp}},
    {ActionId::FileTab1, "file.tab_1", "Switch to Tab 1", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '1'}, {}},
    {ActionId::FileTab2, "file.tab_2", "Switch to Tab 2", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '2'}, {}},
    {ActionId::FileTab3, "file.tab_3", "Switch to Tab 3", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '3'}, {}},
    {ActionId::FileTab4, "file.tab_4", "Switch to Tab 4", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '4'}, {}},
    {ActionId::FileTab5, "file.tab_5", "Switch to Tab 5", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '5'}, {}},
    {ActionId::FileTab6, "file.tab_6", "Switch to Tab 6", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '6'}, {}},
    {ActionId::FileTab7, "file.tab_7", "Switch to Tab 7", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '7'}, {}},
    {ActionId::FileTab8, "file.tab_8", "Switch to Tab 8", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '8'}, {}},
    {ActionId::FileTab9, "file.tab_9", "Switch to Tab 9", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModAlt, '9'}, {}},
    {ActionId::FileSaveSnapshot, "file.save_snapshot", "Save Frame Snapshot...",
     ActionCategory::FileTabs, ShortcutScope::Global, {kModCtrl | kModAlt, 'S'}, {}},
    {ActionId::FileCopyFrame, "file.copy_frame", "Copy Frame to Clipboard",
     ActionCategory::FileTabs, ShortcutScope::Global, {kModCtrl | kModShift, 'C'}, {}},
    {ActionId::FileReload, "file.reload", "Reload Preview", ActionCategory::FileTabs,
     ShortcutScope::Global, {kModNone, vk::F5}, {}},

    // Edit & Navigation
    {ActionId::EditFind, "edit.find", "Find...", ActionCategory::EditNav, ShortcutScope::Editor,
     {kModCtrl, 'F'}, {}},
    {ActionId::EditReplace, "edit.replace", "Replace...", ActionCategory::EditNav,
     ShortcutScope::Editor, {kModCtrl, 'H'}, {}},
    {ActionId::EditToggleComment, "edit.toggle_comment", "Toggle Line Comment",
     ActionCategory::EditNav, ShortcutScope::Editor, {kModCtrl, 'Q'}, {kModCtrl, vk::Slash}},
    {ActionId::EditAutocomplete, "edit.autocomplete", "Trigger Autocomplete",
     ActionCategory::EditNav, ShortcutScope::Editor, {kModCtrl, vk::Space}, {}},
    {ActionId::EditGotoDefinition, "edit.goto_definition", "Go to Definition",
     ActionCategory::EditNav, ShortcutScope::Editor, {kModNone, vk::F12}, {}},
    {ActionId::EditNavigateBack, "edit.navigate_back", "Navigate Back", ActionCategory::EditNav,
     ShortcutScope::Global, {kModCtrl | kModAlt, vk::Left}, {}},
    {ActionId::EditInsertSource, "edit.insert_source", "Insert Source...", ActionCategory::EditNav,
     ShortcutScope::Global, {kModCtrl | kModShift, 'I'}, {}},
    {ActionId::EditZoomIn, "edit.zoom_in", "Editor Zoom In", ActionCategory::EditNav,
     ShortcutScope::Editor, {kModCtrl, vk::Equal}, {}},
    {ActionId::EditZoomOut, "edit.zoom_out", "Editor Zoom Out", ActionCategory::EditNav,
     ShortcutScope::Editor, {kModCtrl, vk::Minus}, {}},
    {ActionId::EditZoomReset, "edit.zoom_reset", "Editor Reset Zoom", ActionCategory::EditNav,
     ShortcutScope::Editor, {kModCtrl | kModAlt, '0'}, {}},
    {ActionId::EditSettings, "edit.settings", "Open Settings...", ActionCategory::EditNav,
     ShortcutScope::Global, {kModCtrl, vk::Comma}, {}},
    {ActionId::EditKeybindings, "edit.keybindings", "Keyboard Shortcuts...",
     ActionCategory::EditNav, ShortcutScope::Global, {kModCtrl | kModAlt, 'K'}, {}},

    // Playback & Timeline (Global)
    {ActionId::VideoPlayPause, "video.play_pause", "Play / Pause", ActionCategory::PlaybackTimeline,
     ShortcutScope::Global, {kModCtrl, 'P'}, {}},
    {ActionId::VideoPrevFrame, "video.prev_frame", "Previous Frame",
     ActionCategory::PlaybackTimeline, ShortcutScope::Global, {kModAlt, vk::Left}, {}},
    {ActionId::VideoNextFrame, "video.next_frame", "Next Frame", ActionCategory::PlaybackTimeline,
     ShortcutScope::Global, {kModAlt, vk::Right}, {}},
    {ActionId::VideoPrevSecond, "video.prev_second", "Back 1 Second",
     ActionCategory::PlaybackTimeline, ShortcutScope::Global, {kModAlt | kModShift, vk::Left}, {}},
    {ActionId::VideoNextSecond, "video.next_second", "Forward 1 Second",
     ActionCategory::PlaybackTimeline, ShortcutScope::Global, {kModAlt | kModShift, vk::Right}, {}},
    {ActionId::VideoGotoFrame, "video.goto_frame", "Go to Frame...",
     ActionCategory::PlaybackTimeline, ShortcutScope::Global, {kModCtrl, 'G'}, {}},
    {ActionId::VideoToggleBookmark, "video.toggle_bookmark", "Toggle Bookmark",
     ActionCategory::PlaybackTimeline, ShortcutScope::Global, {kModCtrl, 'B'}, {}},
    {ActionId::VideoNextBookmark, "video.next_bookmark", "Next Bookmark",
     ActionCategory::PlaybackTimeline, ShortcutScope::Global, {kModNone, vk::F2}, {}},
    {ActionId::VideoPrevBookmark, "video.prev_bookmark", "Previous Bookmark",
     ActionCategory::PlaybackTimeline, ShortcutScope::Global, {kModShift, vk::F2}, {}},

    // Preview Focus (VideoViewport / Timeline)
    {ActionId::PreviewPlayPause, "preview.play_pause", "Play / Pause (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::Space}, {}},
    {ActionId::PreviewPrevFrame, "preview.prev_frame", "Step Back 1 Frame (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::Left}, {}},
    {ActionId::PreviewNextFrame, "preview.next_frame", "Step Forward 1 Frame (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::Right}, {}},
    {ActionId::PreviewPrevSecond, "preview.prev_second", "Step Back 1 Second (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModShift, vk::Left}, {}},
    {ActionId::PreviewNextSecond, "preview.next_second", "Step Forward 1 Second (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModShift, vk::Right}, {}},
    {ActionId::PreviewPrev50, "preview.prev_50", "Step Back 50 Frames (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::PageUp}, {}},
    {ActionId::PreviewNext50, "preview.next_50", "Step Forward 50 Frames (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::PageDown}, {}},
    {ActionId::PreviewPrev100, "preview.prev_100", "Step Back 100 Frames (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModCtrl, vk::Left}, {}},
    {ActionId::PreviewNext100, "preview.next_100", "Step Forward 100 Frames (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModCtrl, vk::Right}, {}},
    {ActionId::PreviewFirstFrame, "preview.first_frame", "First Frame (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::Home}, {}},
    {ActionId::PreviewLastFrame, "preview.last_frame", "Last Frame (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::End}, {}},
    {ActionId::PreviewZoomIn, "preview.zoom_in", "Zoom In (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::Equal}, {}},
    {ActionId::PreviewZoomOut, "preview.zoom_out", "Zoom Out (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, vk::Minus}, {}},
    {ActionId::PreviewZoom100, "preview.zoom_100", "Zoom 100% (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '0'}, {}},
    {ActionId::PreviewZoomFit, "preview.zoom_fit", "Fit to Window (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, 'F'}, {}},
    {ActionId::PreviewTab1, "preview.tab_1", "Switch to Tab 1 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '1'}, {}},
    {ActionId::PreviewTab2, "preview.tab_2", "Switch to Tab 2 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '2'}, {}},
    {ActionId::PreviewTab3, "preview.tab_3", "Switch to Tab 3 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '3'}, {}},
    {ActionId::PreviewTab4, "preview.tab_4", "Switch to Tab 4 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '4'}, {}},
    {ActionId::PreviewTab5, "preview.tab_5", "Switch to Tab 5 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '5'}, {}},
    {ActionId::PreviewTab6, "preview.tab_6", "Switch to Tab 6 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '6'}, {}},
    {ActionId::PreviewTab7, "preview.tab_7", "Switch to Tab 7 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '7'}, {}},
    {ActionId::PreviewTab8, "preview.tab_8", "Switch to Tab 8 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '8'}, {}},
    {ActionId::PreviewTab9, "preview.tab_9", "Switch to Tab 9 (Preview)",
     ActionCategory::PreviewFocus, ShortcutScope::Preview, {kModNone, '9'}, {}},

    // View & Workspace
    {ActionId::ViewToggleFocus, "view.toggle_focus", "Switch Focus: Editor / Video",
     ActionCategory::ViewWorkspace, ShortcutScope::Global, {kModNone, vk::F6}, {}},
    {ActionId::ViewZoomFit, "view.zoom_fit", "Fit to Window", ActionCategory::ViewWorkspace,
     ShortcutScope::Global, {kModCtrl, '1'}, {}},
    {ActionId::ViewZoom100, "view.zoom_100", "Zoom 100%", ActionCategory::ViewWorkspace,
     ShortcutScope::Global, {kModCtrl, '0'}, {}},
    {ActionId::ViewToggleDrawer, "view.toggle_drawer", "Toggle Tool Drawer",
     ActionCategory::ViewWorkspace, ShortcutScope::Global, {kModCtrl, vk::Backslash}, {}},
    {ActionId::ViewToggleSplit, "view.toggle_split", "Toggle Vertical / Horizontal Split",
     ActionCategory::ViewWorkspace, ShortcutScope::Global, {}, {}},
    {ActionId::ViewToggleTheme, "view.toggle_theme", "Toggle Dark / Light Theme",
     ActionCategory::ViewWorkspace, ShortcutScope::Global, {}, {}},

    // Tools & Compare
    {ActionId::ToolsCommandPalette, "tools.command_palette", "Command Palette...",
     ActionCategory::ToolsCompare, ShortcutScope::Global, {kModCtrl | kModShift, 'P'}, {}},
    {ActionId::ToolsCropEditor, "tools.crop_editor", "Crop Editor...", ActionCategory::ToolsCompare,
     ShortcutScope::Global, {kModCtrl | kModAlt, 'C'}, {}},
    {ActionId::ToolsResizeCalc, "tools.resize_calc", "Resize Calculator...",
     ActionCategory::ToolsCompare, ShortcutScope::Global, {kModCtrl | kModAlt, 'R'}, {}},
    {ActionId::ToolsAudioTrim, "tools.audio_trim", "Audio Trim Helper...",
     ActionCategory::ToolsCompare, ShortcutScope::Global, {kModCtrl | kModAlt, 'T'}, {}},
    {ActionId::ToolsCompareWipe, "tools.compare_wipe", "Compare: Split Wipe",
     ActionCategory::ToolsCompare, ShortcutScope::Global, {}, {}},
    {ActionId::ToolsCompareSwap, "tools.compare_swap", "Compare: Swap A & B",
     ActionCategory::ToolsCompare, ShortcutScope::Global, {}, {}},
}};

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    std::transform(s.begin(), s.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string_view trimAscii(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

struct KeyNamePair {
    std::uint32_t code;
    std::string_view canonical;
};

constexpr std::array<KeyNamePair, 38> kNamedKeys = {{
    {vk::Backspace, "Backspace"}, {vk::Tab, "Tab"},         {vk::Return, "Return"},
    {vk::Escape, "Esc"},          {vk::Space, "Space"},     {vk::PageUp, "PgUp"},
    {vk::PageDown, "PgDown"},     {vk::End, "End"},         {vk::Home, "Home"},
    {vk::Left, "Left"},           {vk::Up, "Up"},           {vk::Right, "Right"},
    {vk::Down, "Down"},           {vk::Insert, "Ins"},      {vk::Delete, "Del"},
    {vk::F1, "F1"},               {vk::F2, "F2"},           {vk::F3, "F3"},
    {vk::F4, "F4"},               {vk::F5, "F5"},           {vk::F6, "F6"},
    {vk::F7, "F7"},               {vk::F8, "F8"},           {vk::F9, "F9"},
    {vk::F10, "F10"},             {vk::F11, "F11"},         {vk::F12, "F12"},
    {vk::Semicolon, ";"},         {vk::Equal, "="},         {vk::Comma, ","},
    {vk::Minus, "-"},             {vk::Period, "."},        {vk::Slash, "/"},
    {vk::Grave, "`"},             {vk::BracketLeft, "["},   {vk::Backslash, "\\"},
    {vk::BracketRight, "]"},      {vk::Quote, "'"},
}};

std::string keyCodeToName(std::uint32_t code) {
    if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) {
        return std::string(1, static_cast<char>(code));
    }
    for (const auto& entry : kNamedKeys) {
        if (entry.code == code) {
            return std::string(entry.canonical);
        }
    }
    return {};
}

std::uint32_t nameToKeyCode(std::string_view token) noexcept {
    if (token.size() == 1) {
        const unsigned char c = static_cast<unsigned char>(token[0]);
        if (std::isalpha(c) != 0) return static_cast<std::uint32_t>(std::toupper(c));
        if (std::isdigit(c) != 0) return static_cast<std::uint32_t>(c);
        switch (token[0]) {
            case ';': return vk::Semicolon;
            case '=':
            case '+': return vk::Equal;
            case ',': return vk::Comma;
            case '-': return vk::Minus;
            case '.': return vk::Period;
            case '/': return vk::Slash;
            case '`': return vk::Grave;
            case '[': return vk::BracketLeft;
            case '\\': return vk::Backslash;
            case ']': return vk::BracketRight;
            case '\'': return vk::Quote;
            default: return 0;
        }
    }
    const std::string low = toLowerAscii(token);
    if (low == "pageup" || low == "pgup") return vk::PageUp;
    if (low == "pagedown" || low == "pgdown") return vk::PageDown;
    if (low == "escape" || low == "esc") return vk::Escape;
    if (low == "enter" || low == "return") return vk::Return;
    if (low == "delete" || low == "del") return vk::Delete;
    if (low == "insert" || low == "ins") return vk::Insert;
    if (low == "plus") return vk::Equal;
    if (low == "minus") return vk::Minus;
    if (low == "comma") return vk::Comma;
    if (low == "backslash") return vk::Backslash;
    if (low == "slash") return vk::Slash;
    for (const auto& entry : kNamedKeys) {
        if (toLowerAscii(entry.canonical) == low) {
            return entry.code;
        }
    }
    return 0;
}

}  // namespace

std::uint32_t KeyChord::normalizeVk(std::uint32_t raw_vk) noexcept {
    if (raw_vk == 0x6B) return vk::Equal;   // VK_ADD -> '='
    if (raw_vk == 0x6D) return vk::Minus;   // VK_SUBTRACT -> '-'
    if (raw_vk == 0x6F) return vk::Slash;   // VK_DIVIDE -> '/'
    if (raw_vk >= 0x60 && raw_vk <= 0x69) {
        return '0' + (raw_vk - 0x60);       // VK_NUMPAD0..9 -> '0'..'9'
    }
    return raw_vk;
}

std::string KeyChord::format() const {
    if (!isValid()) {
        return {};
    }
    const std::string key_name = keyCodeToName(normalizeVk(key));
    if (key_name.empty()) {
        return {};
    }
    std::string out;
    if (hasCtrl()) out += "Ctrl+";
    if (hasAlt()) out += "Alt+";
    if (hasShift()) out += "Shift+";
    out += key_name;
    return out;
}

std::optional<KeyChord> KeyChord::parse(std::string_view text) {
    text = trimAscii(text);
    if (text.empty()) {
        return std::nullopt;
    }

    KeyChord chord;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t plus = text.find('+', pos);
        if (plus == pos && pos + 1 == text.size()) {
            plus = std::string_view::npos;
        }
        const std::string_view part =
            trimAscii(plus == std::string_view::npos ? text.substr(pos)
                                                     : text.substr(pos, plus - pos));
        const bool is_last = (plus == std::string_view::npos);
        pos = is_last ? text.size() : (plus + 1);

        if (part.empty()) {
            continue;
        }
        const std::string low = toLowerAscii(part);
        if (!is_last && (low == "ctrl" || low == "control")) {
            chord.mods |= kModCtrl;
        } else if (!is_last && low == "alt") {
            chord.mods |= kModAlt;
        } else if (!is_last && low == "shift") {
            chord.mods |= kModShift;
        } else {
            const std::uint32_t code = nameToKeyCode(part);
            if (code == 0) {
                return std::nullopt;
            }
            chord.key = normalizeVk(code);
        }
    }

    if (!chord.isValid()) {
        return std::nullopt;
    }
    return chord;
}

std::span<const ActionMetadata> allActionMetadata() noexcept {
    return kActions;
}

const ActionMetadata* findActionMetadata(ActionId id) noexcept {
    for (const auto& a : kActions) {
        if (a.id == id) {
            return &a;
        }
    }
    return nullptr;
}

const ActionMetadata* findActionByKey(std::string_view key_id) noexcept {
    for (const auto& a : kActions) {
        if (a.key_id == key_id) {
            return &a;
        }
    }
    return nullptr;
}

std::string_view scopeDisplayName(ShortcutScope scope) noexcept {
    switch (scope) {
        case ShortcutScope::Global: return "Global";
        case ShortcutScope::Editor: return "Editor";
        case ShortcutScope::Preview: return "Preview";
    }
    return "Global";
}

std::string_view categoryDisplayName(ActionCategory category) noexcept {
    switch (category) {
        case ActionCategory::FileTabs: return "File & Tabs";
        case ActionCategory::EditNav: return "Edit & Navigation";
        case ActionCategory::PlaybackTimeline: return "Playback & Timeline";
        case ActionCategory::PreviewFocus: return "Preview Focus";
        case ActionCategory::ViewWorkspace: return "View & Workspace";
        case ActionCategory::ToolsCompare: return "Tools & Compare";
    }
    return "General";
}

bool scopesConflict(ShortcutScope a, ShortcutScope b) noexcept {
    return a == b || a == ShortcutScope::Global || b == ShortcutScope::Global;
}

}  // namespace avsprism::engine
