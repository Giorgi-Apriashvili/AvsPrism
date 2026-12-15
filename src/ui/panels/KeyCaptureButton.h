#pragma once

#include "engine/Keybindings.h"
#include "ui/ThemeManager.h"

#include <QPushButton>
#include <QString>

class QFocusEvent;

namespace avsprism::ui {

class KeyCaptureButton final : public QPushButton {
    Q_OBJECT

public:
    explicit KeyCaptureButton(QWidget* parent = nullptr);

    void setRecording(bool recording);
    [[nodiscard]] bool isRecording() const noexcept { return recording_; }
    void setIdleText(const QString& text);
    void applyTheme(AppTheme theme);

signals:
    void chordCaptured(avsprism::engine::KeyChord chord);
    void recordingCancelled();

protected:
    bool event(QEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    void refreshAppearance();

    bool recording_ = false;
    QString idle_text_;
    QString live_mods_text_;
    AppTheme theme_ = AppTheme::Dark;
};

}  // namespace avsprism::ui
