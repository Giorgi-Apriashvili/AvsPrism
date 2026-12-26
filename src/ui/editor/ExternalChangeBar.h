#pragma once

#include "ui/ThemeManager.h"

#include <QFrame>
#include <QString>

class QLabel;
class QPushButton;

namespace avsprism::ui {

class ExternalChangeBar final : public QFrame {
    Q_OBJECT

public:
    explicit ExternalChangeBar(QWidget* parent = nullptr);

    void showNotification(const QString& script_title, bool has_unsaved_edits);
    void applyTheme(AppTheme theme);

    [[nodiscard]] QLabel* messageLabel() noexcept { return message_label_; }
    [[nodiscard]] QPushButton* reloadButton() noexcept { return reload_btn_; }
    [[nodiscard]] QPushButton* dismissButton() noexcept { return dismiss_btn_; }
    [[nodiscard]] bool isConflict() const noexcept { return conflict_; }

signals:
    void reloadRequested();
    void dismissRequested();

private:
    void updateStyle();

    QLabel* message_label_ = nullptr;
    QPushButton* reload_btn_ = nullptr;
    QPushButton* dismiss_btn_ = nullptr;
    AppTheme theme_ = AppTheme::Dark;
    bool conflict_ = false;
};

}  // namespace avsprism::ui
