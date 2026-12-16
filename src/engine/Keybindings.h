#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

enum class KeyMod : std::uint8_t {
    None = 0,
    Ctrl = 1 << 0,
    Shift = 1 << 1,
    Alt = 1 << 2,
};

constexpr std::uint8_t kModNone = static_cast<std::uint8_t>(KeyMod::None);
constexpr std::uint8_t kModCtrl = static_cast<std::uint8_t>(KeyMod::Ctrl);
constexpr std::uint8_t kModShift = static_cast<std::uint8_t>(KeyMod::Shift);
constexpr std::uint8_t kModAlt = static_cast<std::uint8_t>(KeyMod::Alt);

// Canonical portable key codes (aligned with Win32 VK_* codes so Scintilla needs zero mapping).
namespace vk {
inline constexpr std::uint32_t Backspace = 0x08;
inline constexpr std::uint32_t Tab = 0x09;
inline constexpr std::uint32_t Return = 0x0D;
inline constexpr std::uint32_t Escape = 0x1B;
inline constexpr std::uint32_t Space = 0x20;
inline constexpr std::uint32_t PageUp = 0x21;
inline constexpr std::uint32_t PageDown = 0x22;
inline constexpr std::uint32_t End = 0x23;
inline constexpr std::uint32_t Home = 0x24;
inline constexpr std::uint32_t Left = 0x25;
inline constexpr std::uint32_t Up = 0x26;
inline constexpr std::uint32_t Right = 0x27;
inline constexpr std::uint32_t Down = 0x28;
inline constexpr std::uint32_t Insert = 0x2D;
inline constexpr std::uint32_t Delete = 0x2E;
inline constexpr std::uint32_t F1 = 0x70;
inline constexpr std::uint32_t F2 = 0x71;
inline constexpr std::uint32_t F3 = 0x72;
inline constexpr std::uint32_t F4 = 0x73;
inline constexpr std::uint32_t F5 = 0x74;
inline constexpr std::uint32_t F6 = 0x75;
inline constexpr std::uint32_t F7 = 0x76;
inline constexpr std::uint32_t F8 = 0x77;
inline constexpr std::uint32_t F9 = 0x78;
inline constexpr std::uint32_t F10 = 0x79;
inline constexpr std::uint32_t F11 = 0x7A;
inline constexpr std::uint32_t F12 = 0x7B;
inline constexpr std::uint32_t Semicolon = 0xBA;
inline constexpr std::uint32_t Equal = 0xBB;
inline constexpr std::uint32_t Comma = 0xBC;
inline constexpr std::uint32_t Minus = 0xBD;
inline constexpr std::uint32_t Period = 0xBE;
inline constexpr std::uint32_t Slash = 0xBF;
inline constexpr std::uint32_t Grave = 0xC0;
inline constexpr std::uint32_t BracketLeft = 0xDB;
inline constexpr std::uint32_t Backslash = 0xDC;
inline constexpr std::uint32_t BracketRight = 0xDD;
inline constexpr std::uint32_t Quote = 0xDE;
}  // namespace vk

struct KeyChord {
    std::uint8_t mods = kModNone;
    std::uint32_t key = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept { return key != 0; }
    [[nodiscard]] constexpr bool hasCtrl() const noexcept { return (mods & kModCtrl) != 0; }
    [[nodiscard]] constexpr bool hasShift() const noexcept { return (mods & kModShift) != 0; }
    [[nodiscard]] constexpr bool hasAlt() const noexcept { return (mods & kModAlt) != 0; }

    [[nodiscard]] std::string format() const;
    [[nodiscard]] static std::optional<KeyChord> parse(std::string_view text);
    [[nodiscard]] static std::uint32_t normalizeVk(std::uint32_t raw_vk) noexcept;

    constexpr bool operator==(const KeyChord&) const noexcept = default;
};

enum class ShortcutScope : std::uint8_t {
    Global = 0,
    Editor,
    Preview,
};

enum class ActionCategory : std::uint8_t {
    FileTabs = 0,
    EditNav,
    PlaybackTimeline,
    PreviewFocus,
    ViewWorkspace,
    ToolsCompare,
};

enum class ActionId : std::uint16_t {
    // File & Tabs
    FileNewTab = 0,
    FileOpen,
    FileSave,
    FileSaveAs,
    FileCloseTab,
    FileNextTab,
    FilePrevTab,
    FileTab1,
    FileTab2,
    FileTab3,
    FileTab4,
    FileTab5,
    FileTab6,
    FileTab7,
    FileTab8,
    FileTab9,
    FileSaveSnapshot,
    FileCopyFrame,
    FileReload,

    // Edit & Navigation
    EditFind,
    EditReplace,
    EditToggleComment,
    EditAutocomplete,
    EditGotoDefinition,
    EditNavigateBack,
    EditInsertSource,
    EditZoomIn,
    EditZoomOut,
    EditZoomReset,
    EditSettings,
    EditKeybindings,

    // Playback & Timeline (Global)
    VideoPlayPause,
    VideoPrevFrame,
    VideoNextFrame,
    VideoPrevSecond,
    VideoNextSecond,
    VideoGotoFrame,
    VideoToggleBookmark,
    VideoNextBookmark,
    VideoPrevBookmark,

    // Preview Focus (VideoViewport / Timeline)
    PreviewPlayPause,
    PreviewPrevFrame,
    PreviewNextFrame,
    PreviewPrevSecond,
    PreviewNextSecond,
    PreviewPrev50,
    PreviewNext50,
    PreviewPrev100,
    PreviewNext100,
    PreviewFirstFrame,
    PreviewLastFrame,
    PreviewZoomIn,
    PreviewZoomOut,
    PreviewZoom100,
    PreviewZoomFit,
    PreviewTab1,
    PreviewTab2,
    PreviewTab3,
    PreviewTab4,
    PreviewTab5,
    PreviewTab6,
    PreviewTab7,
    PreviewTab8,
    PreviewTab9,

    // View & Workspace
    ViewToggleFocus,
    ViewZoomFit,
    ViewZoom100,
    ViewToggleDrawer,
    ViewToggleSplit,
    ViewToggleTheme,

    // Tools & Compare
    ToolsCommandPalette,
    ToolsCropEditor,
    ToolsResizeCalc,
    ToolsAudioTrim,
    ToolsCompareWipe,
    ToolsCompareSwap,
};

struct ActionMetadata {
    ActionId id = ActionId::FileNewTab;
    std::string_view key_id;  // stable INI key, e.g. "file.reload"
    std::string_view title;
    ActionCategory category = ActionCategory::FileTabs;
    ShortcutScope scope = ShortcutScope::Global;
    KeyChord default_primary{};
    KeyChord default_secondary{};
};

[[nodiscard]] constexpr std::optional<int> tabIndexForAction(ActionId id) noexcept {
    const auto raw = static_cast<std::uint16_t>(id);
    const auto f1 = static_cast<std::uint16_t>(ActionId::FileTab1);
    const auto f9 = static_cast<std::uint16_t>(ActionId::FileTab9);
    if (raw >= f1 && raw <= f9) {
        return static_cast<int>(raw - f1);
    }
    const auto p1 = static_cast<std::uint16_t>(ActionId::PreviewTab1);
    const auto p9 = static_cast<std::uint16_t>(ActionId::PreviewTab9);
    if (raw >= p1 && raw <= p9) {
        return static_cast<int>(raw - p1);
    }
    return std::nullopt;
}

[[nodiscard]] constexpr bool isGlobalTabSwitchAction(ActionId id) noexcept {
    const auto raw = static_cast<std::uint16_t>(id);
    return raw >= static_cast<std::uint16_t>(ActionId::FileTab1) &&
           raw <= static_cast<std::uint16_t>(ActionId::FileTab9);
}

[[nodiscard]] std::span<const ActionMetadata> allActionMetadata() noexcept;
[[nodiscard]] const ActionMetadata* findActionMetadata(ActionId id) noexcept;
[[nodiscard]] const ActionMetadata* findActionByKey(std::string_view key_id) noexcept;
[[nodiscard]] std::string_view scopeDisplayName(ShortcutScope scope) noexcept;
[[nodiscard]] std::string_view categoryDisplayName(ActionCategory category) noexcept;
[[nodiscard]] bool scopesConflict(ShortcutScope a, ShortcutScope b) noexcept;

class KeybindingMap final {
public:
    [[nodiscard]] KeyChord primaryChord(ActionId id) const noexcept;
    [[nodiscard]] std::vector<KeyChord> effectiveChords(ActionId id) const;
    [[nodiscard]] std::string displayString(ActionId id) const;

    [[nodiscard]] bool isCustomized(ActionId id) const;
    [[nodiscard]] std::size_t customizedCount() const noexcept { return overrides_.size(); }

    void setBinding(ActionId id, KeyChord chord);
    void clearBinding(ActionId id);
    void resetAction(ActionId id);
    void resetAll() noexcept { overrides_.clear(); }

    [[nodiscard]] std::vector<ActionId> findConflicts(ActionId target, KeyChord candidate) const;
    [[nodiscard]] std::optional<ActionId> matchChord(KeyChord chord,
                                                     ShortcutScope active_scope) const noexcept;
    [[nodiscard]] std::optional<ActionId> matchExactScope(KeyChord chord,
                                                          ShortcutScope scope) const noexcept;

    [[nodiscard]] const std::map<std::string, std::string>& overrides() const noexcept {
        return overrides_;
    }
    bool setOverrideFromIni(std::string_view key_id, std::string_view raw_chord);

    bool operator==(const KeybindingMap&) const noexcept = default;

private:
    std::map<std::string, std::string> overrides_;
};

}  // namespace avsprism::engine
