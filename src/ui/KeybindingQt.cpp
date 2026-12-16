#include "ui/KeybindingQt.h"

namespace avsprism::ui {

namespace {

std::uint32_t qtKeyCodeToVk(int qt_key) noexcept {
    if (qt_key >= Qt::Key_A && qt_key <= Qt::Key_Z) {
        return static_cast<std::uint32_t>('A' + (qt_key - Qt::Key_A));
    }
    if (qt_key >= Qt::Key_0 && qt_key <= Qt::Key_9) {
        return static_cast<std::uint32_t>('0' + (qt_key - Qt::Key_0));
    }
    if (qt_key >= Qt::Key_F1 && qt_key <= Qt::Key_F12) {
        return engine::vk::F1 + static_cast<std::uint32_t>(qt_key - Qt::Key_F1);
    }
    switch (qt_key) {
        case Qt::Key_Backspace: return engine::vk::Backspace;
        case Qt::Key_Tab:
        case Qt::Key_Backtab: return engine::vk::Tab;
        case Qt::Key_Return:
        case Qt::Key_Enter: return engine::vk::Return;
        case Qt::Key_Escape: return engine::vk::Escape;
        case Qt::Key_Space: return engine::vk::Space;
        case Qt::Key_PageUp: return engine::vk::PageUp;
        case Qt::Key_PageDown: return engine::vk::PageDown;
        case Qt::Key_End: return engine::vk::End;
        case Qt::Key_Home: return engine::vk::Home;
        case Qt::Key_Left: return engine::vk::Left;
        case Qt::Key_Up: return engine::vk::Up;
        case Qt::Key_Right: return engine::vk::Right;
        case Qt::Key_Down: return engine::vk::Down;
        case Qt::Key_Insert: return engine::vk::Insert;
        case Qt::Key_Delete: return engine::vk::Delete;
        case Qt::Key_Semicolon:
        case Qt::Key_Colon: return engine::vk::Semicolon;
        case Qt::Key_Equal:
        case Qt::Key_Plus: return engine::vk::Equal;
        case Qt::Key_Comma:
        case Qt::Key_Less: return engine::vk::Comma;
        case Qt::Key_Minus:
        case Qt::Key_Underscore: return engine::vk::Minus;
        case Qt::Key_Period:
        case Qt::Key_Greater: return engine::vk::Period;
        case Qt::Key_Slash:
        case Qt::Key_Question: return engine::vk::Slash;
        case Qt::Key_QuoteLeft:
        case Qt::Key_AsciiTilde: return engine::vk::Grave;
        case Qt::Key_BracketLeft:
        case Qt::Key_BraceLeft: return engine::vk::BracketLeft;
        case Qt::Key_Backslash:
        case Qt::Key_Bar: return engine::vk::Backslash;
        case Qt::Key_BracketRight:
        case Qt::Key_BraceRight: return engine::vk::BracketRight;
        case Qt::Key_Apostrophe:
        case Qt::Key_QuoteDbl: return engine::vk::Quote;
        default: return 0;
    }
}

int vkToQtKey(std::uint32_t code) noexcept {
    code = engine::KeyChord::normalizeVk(code);
    if (code >= 'A' && code <= 'Z') {
        return Qt::Key_A + static_cast<int>(code - 'A');
    }
    if (code >= '0' && code <= '9') {
        return Qt::Key_0 + static_cast<int>(code - '0');
    }
    if (code >= engine::vk::F1 && code <= engine::vk::F12) {
        return Qt::Key_F1 + static_cast<int>(code - engine::vk::F1);
    }
    switch (code) {
        case engine::vk::Backspace: return Qt::Key_Backspace;
        case engine::vk::Tab: return Qt::Key_Tab;
        case engine::vk::Return: return Qt::Key_Return;
        case engine::vk::Escape: return Qt::Key_Escape;
        case engine::vk::Space: return Qt::Key_Space;
        case engine::vk::PageUp: return Qt::Key_PageUp;
        case engine::vk::PageDown: return Qt::Key_PageDown;
        case engine::vk::End: return Qt::Key_End;
        case engine::vk::Home: return Qt::Key_Home;
        case engine::vk::Left: return Qt::Key_Left;
        case engine::vk::Up: return Qt::Key_Up;
        case engine::vk::Right: return Qt::Key_Right;
        case engine::vk::Down: return Qt::Key_Down;
        case engine::vk::Insert: return Qt::Key_Insert;
        case engine::vk::Delete: return Qt::Key_Delete;
        case engine::vk::Semicolon: return Qt::Key_Semicolon;
        case engine::vk::Equal: return Qt::Key_Equal;
        case engine::vk::Comma: return Qt::Key_Comma;
        case engine::vk::Minus: return Qt::Key_Minus;
        case engine::vk::Period: return Qt::Key_Period;
        case engine::vk::Slash: return Qt::Key_Slash;
        case engine::vk::Grave: return Qt::Key_QuoteLeft;
        case engine::vk::BracketLeft: return Qt::Key_BracketLeft;
        case engine::vk::Backslash: return Qt::Key_Backslash;
        case engine::vk::BracketRight: return Qt::Key_BracketRight;
        case engine::vk::Quote: return Qt::Key_Apostrophe;
        default: return 0;
    }
}

}  // namespace

engine::KeyChord qtKeyToChord(int qt_key, Qt::KeyboardModifiers mods) noexcept {
    if (qt_key == Qt::Key_Control || qt_key == Qt::Key_Shift || qt_key == Qt::Key_Alt ||
        qt_key == Qt::Key_Meta || qt_key == Qt::Key_AltGr) {
        return {};
    }
    const std::uint32_t code = qtKeyCodeToVk(qt_key);
    if (code == 0) {
        return {};
    }
    engine::KeyChord chord;
    chord.key = code;
    if ((mods & Qt::ControlModifier) != 0) chord.mods |= engine::kModCtrl;
    if ((mods & Qt::AltModifier) != 0) chord.mods |= engine::kModAlt;
    if ((mods & Qt::ShiftModifier) != 0 || qt_key == Qt::Key_Backtab) {
        // On US keyboards pressing '+' produces Key_Plus + ShiftModifier; treat un-modified '+' as '='
        const bool bare_plus =
            (qt_key == Qt::Key_Plus && (mods & (Qt::ControlModifier | Qt::AltModifier)) == 0);
        if (!bare_plus) {
            chord.mods |= engine::kModShift;
        }
    }
    return chord;
}

QKeySequence chordToQtSequence(const engine::KeyChord& chord) {
    if (!chord.isValid()) {
        return {};
    }
    const int qt_key = vkToQtKey(chord.key);
    if (qt_key == 0) {
        return {};
    }
    Qt::KeyboardModifiers mods = Qt::NoModifier;
    if (chord.hasCtrl()) mods |= Qt::ControlModifier;
    if (chord.hasShift()) mods |= Qt::ShiftModifier;
    if (chord.hasAlt()) mods |= Qt::AltModifier;
    return QKeySequence(QKeyCombination(mods, static_cast<Qt::Key>(qt_key)));
}

QList<QKeySequence> effectiveQtSequences(const engine::KeybindingMap& kb, engine::ActionId id) {
    QList<QKeySequence> list;
    for (const auto& c : kb.effectiveChords(id)) {
        const QKeySequence seq = chordToQtSequence(c);
        if (!seq.isEmpty()) {
            list.push_back(seq);
            if (c.key == engine::vk::Tab && c.hasShift()) {
                Qt::KeyboardModifiers mods = Qt::ShiftModifier;
                if (c.hasCtrl()) mods |= Qt::ControlModifier;
                if (c.hasAlt()) mods |= Qt::AltModifier;
                list.push_back(QKeySequence(QKeyCombination(mods, Qt::Key_Backtab)));
            }
        }
    }
    return list;
}

QString formatShortcutHint(const engine::KeybindingMap& kb, engine::ActionId id) {
    return QString::fromStdString(kb.displayString(id));
}

std::optional<PreviewKeyAction> mapPreviewKeyEvent(const QKeyEvent* event,
                                                   const engine::KeybindingMap* kb) noexcept {
    if (event == nullptr) {
        return std::nullopt;
    }
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        return PreviewKeyAction::FocusEditor;
    }

    const engine::KeyChord chord = qtKeyToChord(event->key(), event->modifiers());
    if (!chord.isValid()) {
        return std::nullopt;
    }
    const engine::KeybindingMap default_kb;
    const engine::KeybindingMap& map = (kb != nullptr) ? *kb : default_kb;

    if (const auto act = map.matchExactScope(chord, engine::ShortcutScope::Preview)) {
        switch (*act) {
            case engine::ActionId::PreviewPlayPause: return PreviewKeyAction::TogglePlay;
            case engine::ActionId::PreviewPrevFrame: return PreviewKeyAction::StepPrevFrame;
            case engine::ActionId::PreviewNextFrame: return PreviewKeyAction::StepNextFrame;
            case engine::ActionId::PreviewPrevSecond: return PreviewKeyAction::StepPrevSecond;
            case engine::ActionId::PreviewNextSecond: return PreviewKeyAction::StepNextSecond;
            case engine::ActionId::PreviewPrev50: return PreviewKeyAction::StepPrev50;
            case engine::ActionId::PreviewNext50: return PreviewKeyAction::StepNext50;
            case engine::ActionId::PreviewPrev100: return PreviewKeyAction::StepPrev100;
            case engine::ActionId::PreviewNext100: return PreviewKeyAction::StepNext100;
            case engine::ActionId::PreviewFirstFrame: return PreviewKeyAction::JumpFirstFrame;
            case engine::ActionId::PreviewLastFrame: return PreviewKeyAction::JumpLastFrame;
            case engine::ActionId::PreviewZoomIn: return PreviewKeyAction::ZoomIn;
            case engine::ActionId::PreviewZoomOut: return PreviewKeyAction::ZoomOut;
            case engine::ActionId::PreviewZoom100: return PreviewKeyAction::Zoom100;
            case engine::ActionId::PreviewZoomFit: return PreviewKeyAction::ZoomFit;
            case engine::ActionId::PreviewTab1: return PreviewKeyAction::SelectTab1;
            case engine::ActionId::PreviewTab2: return PreviewKeyAction::SelectTab2;
            case engine::ActionId::PreviewTab3: return PreviewKeyAction::SelectTab3;
            case engine::ActionId::PreviewTab4: return PreviewKeyAction::SelectTab4;
            case engine::ActionId::PreviewTab5: return PreviewKeyAction::SelectTab5;
            case engine::ActionId::PreviewTab6: return PreviewKeyAction::SelectTab6;
            case engine::ActionId::PreviewTab7: return PreviewKeyAction::SelectTab7;
            case engine::ActionId::PreviewTab8: return PreviewKeyAction::SelectTab8;
            case engine::ActionId::PreviewTab9: return PreviewKeyAction::SelectTab9;
            default: break;
        }
    }
    if (const auto gact = map.matchExactScope(chord, engine::ShortcutScope::Global);
        gact.has_value() && *gact == engine::ActionId::ViewToggleFocus) {
        return PreviewKeyAction::FocusEditor;
    }
    return std::nullopt;
}

}  // namespace avsprism::ui
