#include "ui/panels/KeyCaptureButton.h"
#include "ui/KeybindingQt.h"

#include <QEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QStringList>

namespace avsprism::ui {

KeyCaptureButton::KeyCaptureButton(QWidget* parent) : QPushButton(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(30);
    connect(this, &QPushButton::clicked, this, [this]() { setRecording(!recording_); });
    refreshAppearance();
}

void KeyCaptureButton::setRecording(bool recording) {
    if (recording_ == recording) {
        return;
    }
    recording_ = recording;
    live_mods_text_.clear();
    if (recording_) {
        setFocus(Qt::MouseFocusReason);
    }
    refreshAppearance();
}

void KeyCaptureButton::setIdleText(const QString& text) {
    idle_text_ = text;
    if (!recording_) {
        refreshAppearance();
    }
}

void KeyCaptureButton::applyTheme(AppTheme theme) {
    theme_ = theme;
    refreshAppearance();
}

void KeyCaptureButton::refreshAppearance() {
    const auto c = ThemeManager::colors(theme_);
    const QString mono = ThemeManager::preferredMonoFontFamily();
    if (recording_) {
        const QString prompt = live_mods_text_.isEmpty()
                                   ? QStringLiteral("Press shortcut keys... (Esc cancels)")
                                   : (live_mods_text_ + QStringLiteral("..."));
        setText(prompt);
        setStyleSheet(
            QStringLiteral("QPushButton { background: rgba(%1,%2,%3,38); color: %4; "
                           "border: 1.5px solid %4; border-radius: 5px; padding: 4px 12px; "
                           "font-family: '%5', Consolas, monospace; font-size: 9pt; font-weight: 600; }")
                .arg(c.accent.red()).arg(c.accent.green()).arg(c.accent.blue())
                .arg(c.accent.name(), mono));
    } else {
        setText(idle_text_.isEmpty() ? QStringLiteral("Record Shortcut...") : idle_text_);
        setStyleSheet(
            QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %3; "
                           "border-radius: 5px; padding: 4px 12px; "
                           "font-family: '%4', Consolas, monospace; font-size: 9pt; }"
                           "QPushButton:hover { border-color: %5; }")
                .arg(c.control_bg.name(), c.text_primary.name(), c.border.name(), mono,
                     c.accent.name()));
    }
}

bool KeyCaptureButton::event(QEvent* event) {
    if (recording_) {
        if (event->type() == QEvent::ShortcutOverride) {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::KeyPress) {
            const auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Escape && ke->modifiers() == Qt::NoModifier) {
                setRecording(false);
                emit recordingCancelled();
                event->accept();
                return true;
            }
            const auto chord = qtKeyToChord(ke->key(), ke->modifiers());
            if (chord.isValid()) {
                setRecording(false);
                emit chordCaptured(chord);
                event->accept();
                return true;
            }
            QStringList mods;
            if ((ke->modifiers() & Qt::ControlModifier) != 0) mods << QStringLiteral("Ctrl");
            if ((ke->modifiers() & Qt::AltModifier) != 0) mods << QStringLiteral("Alt");
            if ((ke->modifiers() & Qt::ShiftModifier) != 0) mods << QStringLiteral("Shift");
            live_mods_text_ =
                mods.isEmpty() ? QString() : (mods.join(QLatin1Char('+')) + QLatin1Char('+'));
            refreshAppearance();
            event->accept();
            return true;
        }
    }
    return QPushButton::event(event);
}

void KeyCaptureButton::focusOutEvent(QFocusEvent* event) {
    if (recording_) {
        setRecording(false);
    }
    QPushButton::focusOutEvent(event);
}

}  // namespace avsprism::ui
