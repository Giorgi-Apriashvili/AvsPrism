#include "engine/Keybindings.h"

#include <catch2/catch_test_macros.hpp>

#include <unordered_set>

using namespace avsprism::engine;

TEST_CASE("KeyChord parses, formats, and normalizes numpad and modifier combinations",
          "[engine][keybindings]") {
    const auto c1 = KeyChord::parse("Ctrl+Shift+P");
    REQUIRE(c1.has_value());
    REQUIRE(c1->hasCtrl());
    REQUIRE(c1->hasShift());
    REQUIRE_FALSE(c1->hasAlt());
    REQUIRE(c1->key == 'P');
    REQUIRE(c1->format() == "Ctrl+Shift+P");

    const auto c2 = KeyChord::parse("ctrl+alt+left");
    REQUIRE(c2.has_value());
    REQUIRE(c2->format() == "Ctrl+Alt+Left");

    const auto c3 = KeyChord::parse("Ctrl+PageDown");
    REQUIRE(c3.has_value());
    REQUIRE(c3->format() == "Ctrl+PgDown");

    const auto c4 = KeyChord::parse("Ctrl++");
    REQUIRE(c4.has_value());
    REQUIRE(c4->key == vk::Equal);
    REQUIRE(c4->format() == "Ctrl+=");

    const auto c5 = KeyChord::parse("Ctrl+\\");
    REQUIRE(c5.has_value());
    REQUIRE(c5->key == vk::Backslash);
    REQUIRE(c5->format() == "Ctrl+\\");

    // Numpad operators & digits normalize to main keyboard VKs
    REQUIRE(KeyChord::normalizeVk(0x6B) == vk::Equal);
    REQUIRE(KeyChord::normalizeVk(0x6D) == vk::Minus);
    REQUIRE(KeyChord::normalizeVk(0x6F) == vk::Slash);
    REQUIRE(KeyChord::normalizeVk(0x65) == '5');

    REQUIRE_FALSE(KeyChord::parse("").has_value());
    REQUIRE_FALSE(KeyChord::parse("Ctrl+").has_value());
    REQUIRE_FALSE(KeyChord::parse("Ctrl+BogusKey").has_value());
}

TEST_CASE("Default KeybindingMap has unique keys, zero default conflicts, and scope-aware matching",
          "[engine][keybindings]") {
    const KeybindingMap defaults;
    std::unordered_set<std::string> seen_ids;

    for (const auto& meta : allActionMetadata()) {
        REQUIRE(seen_ids.insert(std::string(meta.key_id)).second);
        REQUIRE(findActionMetadata(meta.id) == &meta);
        REQUIRE(findActionByKey(meta.key_id) == &meta);

        // No default action should conflict with any other default action in compatible scope
        if (meta.default_primary.isValid()) {
            const auto conflicts = defaults.findConflicts(meta.id, meta.default_primary);
            REQUIRE(conflicts.empty());
        }
        if (meta.default_secondary.isValid()) {
            const auto conflicts = defaults.findConflicts(meta.id, meta.default_secondary);
            REQUIRE(conflicts.empty());
        }
    }

    // Scope isolation: Space matches PreviewPlayPause in Preview, nothing in Editor
    REQUIRE(defaults.matchChord({kModNone, vk::Space}, ShortcutScope::Preview) ==
            ActionId::PreviewPlayPause);
    REQUIRE_FALSE(defaults.matchChord({kModNone, vk::Space}, ShortcutScope::Editor).has_value());

    // Global actions match in both Editor and Preview scopes
    REQUIRE(defaults.matchChord({kModNone, vk::F5}, ShortcutScope::Editor) == ActionId::FileReload);
    REQUIRE(defaults.matchChord({kModNone, vk::F5}, ShortcutScope::Preview) == ActionId::FileReload);

    // Secondary defaults work (Ctrl+/ for Toggle Comment, Ctrl+F4 for Close Tab)
    REQUIRE(defaults.matchChord({kModCtrl, vk::Slash}, ShortcutScope::Editor) ==
            ActionId::EditToggleComment);
    REQUIRE(defaults.matchChord({kModCtrl, vk::F4}, ShortcutScope::Global) ==
            ActionId::FileCloseTab);

    // Direct tab switching: bare 1..9 (and Numpad 1..9) in Preview only; Alt+1..9 globally
    for (int i = 0; i < 9; ++i) {
        const auto digit_vk = static_cast<std::uint32_t>('1' + i);
        const auto numpad_vk = static_cast<std::uint32_t>(0x61 + i);
        const auto prev_act = static_cast<ActionId>(
            static_cast<std::uint16_t>(ActionId::PreviewTab1) + static_cast<std::uint16_t>(i));
        const auto file_act = static_cast<ActionId>(
            static_cast<std::uint16_t>(ActionId::FileTab1) + static_cast<std::uint16_t>(i));

        REQUIRE(tabIndexForAction(prev_act) == i);
        REQUIRE(tabIndexForAction(file_act) == i);
        REQUIRE(isGlobalTabSwitchAction(file_act));
        REQUIRE_FALSE(isGlobalTabSwitchAction(prev_act));

        REQUIRE(defaults.matchChord({kModNone, digit_vk}, ShortcutScope::Preview) == prev_act);
        REQUIRE(defaults.matchChord({kModNone, KeyChord::normalizeVk(numpad_vk)},
                                    ShortcutScope::Preview) == prev_act);
        REQUIRE_FALSE(defaults.matchChord({kModNone, digit_vk}, ShortcutScope::Editor).has_value());

        REQUIRE(defaults.matchChord({kModAlt, digit_vk}, ShortcutScope::Editor) == file_act);
        REQUIRE(defaults.matchChord({kModAlt, digit_vk}, ShortcutScope::Preview) == file_act);
        // Ctrl+Alt+digit (AltGr on international keyboards) must not trigger Alt+digit tab switch
        REQUIRE_FALSE(defaults.matchChord({kModCtrl | kModAlt, digit_vk}, ShortcutScope::Editor)
                          .has_value());
    }
    REQUIRE_FALSE(tabIndexForAction(ActionId::FileNextTab).has_value());
    REQUIRE_FALSE(isGlobalTabSwitchAction(ActionId::FileNextTab));
}

TEST_CASE("KeybindingMap supports rebinding, conflict detection, unbinding, and reset",
          "[engine][keybindings]") {
    KeybindingMap kb;
    REQUIRE(kb.customizedCount() == 0);

    // Rebind Reload Preview from F5 -> F9
    kb.setBinding(ActionId::FileReload, {kModNone, vk::F9});
    REQUIRE(kb.isCustomized(ActionId::FileReload));
    REQUIRE(kb.displayString(ActionId::FileReload) == "F9");
    REQUIRE(kb.matchChord({kModNone, vk::F9}, ShortcutScope::Editor) == ActionId::FileReload);
    REQUIRE_FALSE(kb.matchChord({kModNone, vk::F5}, ShortcutScope::Editor).has_value());

    // Conflict detection: binding EditGotoDefinition (Editor) to Ctrl+S (Global) conflicts with FileSave
    const auto c_global = kb.findConflicts(ActionId::EditGotoDefinition, {kModCtrl, 'S'});
    REQUIRE(c_global.size() == 1);
    REQUIRE(c_global[0] == ActionId::FileSave);

    // Editor vs Preview do NOT conflict with each other!
    const auto c_cross = kb.findConflicts(ActionId::EditFind, {kModNone, vk::Space});
    REQUIRE(c_cross.empty());

    // Preview vs Preview DOES conflict!
    const auto c_prev = kb.findConflicts(ActionId::PreviewZoomFit, {kModNone, vk::Space});
    REQUIRE(c_prev.size() == 1);
    REQUIRE(c_prev[0] == ActionId::PreviewPlayPause);

    // Explicitly unbinding removes default primary & secondary bindings
    kb.clearBinding(ActionId::FileCloseTab);
    REQUIRE(kb.isCustomized(ActionId::FileCloseTab));
    REQUIRE(kb.effectiveChords(ActionId::FileCloseTab).empty());
    REQUIRE_FALSE(kb.matchChord({kModCtrl, 'W'}, ShortcutScope::Global).has_value());
    REQUIRE_FALSE(kb.matchChord({kModCtrl, vk::F4}, ShortcutScope::Global).has_value());

    // Resetting single action restores default & clears its override
    kb.resetAction(ActionId::FileCloseTab);
    REQUIRE_FALSE(kb.isCustomized(ActionId::FileCloseTab));
    REQUIRE(kb.matchChord({kModCtrl, 'W'}, ShortcutScope::Global) == ActionId::FileCloseTab);

    // Re-setting to default primary also clears the override cleanly
    kb.setBinding(ActionId::FileReload, {kModNone, vk::F5});
    REQUIRE(kb.customizedCount() == 0);
}
