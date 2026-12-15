#pragma once

#include "engine/Keybindings.h"
#include "ui/preview/VideoViewport.h"

#include <QKeyEvent>
#include <QKeySequence>
#include <QList>
#include <QString>

#include <optional>

namespace avsprism::ui {

[[nodiscard]] engine::KeyChord qtKeyToChord(int qt_key, Qt::KeyboardModifiers mods) noexcept;
[[nodiscard]] QKeySequence chordToQtSequence(const engine::KeyChord& chord);
[[nodiscard]] QList<QKeySequence> effectiveQtSequences(const engine::KeybindingMap& kb,
                                                       engine::ActionId id);
[[nodiscard]] QString formatShortcutHint(const engine::KeybindingMap& kb, engine::ActionId id);
[[nodiscard]] std::optional<PreviewKeyAction> mapPreviewKeyEvent(
    const QKeyEvent* event, const engine::KeybindingMap* kb) noexcept;

}  // namespace avsprism::ui
