#include "engine/Keybindings.h"

#include <algorithm>
#include <cctype>

namespace avsprism::engine {

namespace {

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

}  // namespace

KeyChord KeybindingMap::primaryChord(ActionId id) const noexcept {
    const auto* meta = findActionMetadata(id);
    if (meta == nullptr) {
        return {};
    }
    const auto it = overrides_.find(std::string(meta->key_id));
    if (it != overrides_.end()) {
        if (it->second.empty()) {
            return {};
        }
        return KeyChord::parse(it->second).value_or(KeyChord{});
    }
    return meta->default_primary;
}

std::vector<KeyChord> KeybindingMap::effectiveChords(ActionId id) const {
    const auto* meta = findActionMetadata(id);
    if (meta == nullptr) {
        return {};
    }
    const auto it = overrides_.find(std::string(meta->key_id));
    if (it != overrides_.end()) {
        if (it->second.empty()) {
            return {};
        }
        if (auto parsed = KeyChord::parse(it->second); parsed.has_value()) {
            return {*parsed};
        }
        return {};
    }
    std::vector<KeyChord> out;
    if (meta->default_primary.isValid()) {
        out.push_back(meta->default_primary);
    }
    if (meta->default_secondary.isValid()) {
        out.push_back(meta->default_secondary);
    }
    return out;
}

std::string KeybindingMap::displayString(ActionId id) const {
    const KeyChord c = primaryChord(id);
    return c.isValid() ? c.format() : std::string{};
}

bool KeybindingMap::isCustomized(ActionId id) const {
    const auto* meta = findActionMetadata(id);
    if (meta == nullptr) {
        return false;
    }
    return overrides_.contains(std::string(meta->key_id));
}

void KeybindingMap::setBinding(ActionId id, KeyChord chord) {
    const auto* meta = findActionMetadata(id);
    if (meta == nullptr) {
        return;
    }
    if (!chord.isValid()) {
        clearBinding(id);
        return;
    }
    chord.key = KeyChord::normalizeVk(chord.key);
    if (chord == meta->default_primary) {
        overrides_.erase(std::string(meta->key_id));
        return;
    }
    overrides_[std::string(meta->key_id)] = chord.format();
}

void KeybindingMap::clearBinding(ActionId id) {
    const auto* meta = findActionMetadata(id);
    if (meta == nullptr) {
        return;
    }
    if (!meta->default_primary.isValid() && !meta->default_secondary.isValid()) {
        overrides_.erase(std::string(meta->key_id));
        return;
    }
    overrides_[std::string(meta->key_id)] = std::string{};
}

void KeybindingMap::resetAction(ActionId id) {
    const auto* meta = findActionMetadata(id);
    if (meta != nullptr) {
        overrides_.erase(std::string(meta->key_id));
    }
}

std::vector<ActionId> KeybindingMap::findConflicts(ActionId target, KeyChord candidate) const {
    std::vector<ActionId> conflicts;
    if (!candidate.isValid()) {
        return conflicts;
    }
    candidate.key = KeyChord::normalizeVk(candidate.key);
    const auto* target_meta = findActionMetadata(target);
    if (target_meta == nullptr) {
        return conflicts;
    }

    for (const auto& meta : allActionMetadata()) {
        if (meta.id == target || !scopesConflict(target_meta->scope, meta.scope)) {
            continue;
        }
        const auto chords = effectiveChords(meta.id);
        if (std::find(chords.begin(), chords.end(), candidate) != chords.end()) {
            conflicts.push_back(meta.id);
        }
    }
    return conflicts;
}

std::optional<ActionId> KeybindingMap::matchExactScope(KeyChord chord,
                                                       ShortcutScope scope) const noexcept {
    if (!chord.isValid()) {
        return std::nullopt;
    }
    chord.key = KeyChord::normalizeVk(chord.key);
    for (const auto& meta : allActionMetadata()) {
        if (meta.scope != scope) {
            continue;
        }
        const auto it = overrides_.find(std::string(meta.key_id));
        if (it != overrides_.end()) {
            if (!it->second.empty()) {
                if (const auto parsed = KeyChord::parse(it->second);
                    parsed.has_value() && *parsed == chord) {
                    return meta.id;
                }
            }
        } else {
            if (meta.default_primary == chord || meta.default_secondary == chord) {
                return meta.id;
            }
        }
    }
    return std::nullopt;
}

std::optional<ActionId> KeybindingMap::matchChord(KeyChord chord,
                                                  ShortcutScope active_scope) const noexcept {
    if (!chord.isValid()) {
        return std::nullopt;
    }
    if (active_scope != ShortcutScope::Global) {
        if (auto local = matchExactScope(chord, active_scope); local.has_value()) {
            return local;
        }
    }
    return matchExactScope(chord, ShortcutScope::Global);
}

bool KeybindingMap::setOverrideFromIni(std::string_view key_id, std::string_view raw_chord) {
    const auto* meta = findActionByKey(key_id);
    if (meta == nullptr) {
        return false;
    }
    const std::string_view trimmed = trimAscii(raw_chord);
    if (trimmed.empty() || toLowerAscii(trimmed) == "none") {
        clearBinding(meta->id);
        return true;
    }
    const auto parsed = KeyChord::parse(trimmed);
    if (!parsed.has_value()) {
        return false;
    }
    setBinding(meta->id, *parsed);
    return true;
}

}  // namespace avsprism::engine
