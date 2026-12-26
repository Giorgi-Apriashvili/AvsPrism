#include "ui/editor/ExternalChangeBar.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace avsprism::ui {

ExternalChangeBar::ExternalChangeBar(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("ExternalChangeBar"));
    setFrameShape(QFrame::NoFrame);

    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(10, 5, 10, 5);
    lay->setSpacing(8);

    message_label_ = new QLabel(this);
    message_label_->setWordWrap(false);
    lay->addWidget(message_label_, 1);

    reload_btn_ = new QPushButton(QStringLiteral("Reload from Disk"), this);
    reload_btn_->setProperty("accent", true);
    reload_btn_->setFixedHeight(24);
    lay->addWidget(reload_btn_);

    dismiss_btn_ = new QPushButton(QStringLiteral("Keep My Edits"), this);
    dismiss_btn_->setFixedHeight(24);
    lay->addWidget(dismiss_btn_);

    connect(reload_btn_, &QPushButton::clicked, this, &ExternalChangeBar::reloadRequested);
    connect(dismiss_btn_, &QPushButton::clicked, this, &ExternalChangeBar::dismissRequested);

    updateStyle();
    hide();
}

void ExternalChangeBar::showNotification(const QString& script_title, bool has_unsaved_edits) {
    conflict_ = has_unsaved_edits;
    if (has_unsaved_edits) {
        message_label_->setText(
            QStringLiteral("%1 was modified on disk while you have unsaved edits.")
                .arg(script_title));
        dismiss_btn_->setText(QStringLiteral("Keep My Edits"));
    } else {
        message_label_->setText(
            QStringLiteral("%1 was modified outside AvsPrism.").arg(script_title));
        dismiss_btn_->setText(QStringLiteral("Dismiss"));
    }
    updateStyle();
    show();
}

void ExternalChangeBar::applyTheme(AppTheme theme) {
    theme_ = theme;
    updateStyle();
}

void ExternalChangeBar::updateStyle() {
    const auto c = ThemeManager::colors(theme_);
    const QColor bg =
        conflict_ ? (theme_ == AppTheme::Dark ? QColor(0x2D, 0x24, 0x16) : QColor(0xFE, 0xF3, 0xC7))
                  : (theme_ == AppTheme::Dark ? QColor(0x17, 0x25, 0x36) : QColor(0xE0, 0xF2, 0xFE));
    const QColor border = conflict_ ? c.warning : c.accent;
    setStyleSheet(QStringLiteral("#ExternalChangeBar { background: %1; border-bottom: 1px solid %2; }"
                                 "#ExternalChangeBar QLabel { color: %3; font-weight: 500; }")
                      .arg(bg.name(), border.name(), c.text_primary.name()));
}

}  // namespace avsprism::ui
