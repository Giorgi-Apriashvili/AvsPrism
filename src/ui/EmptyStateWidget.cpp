#include "ui/EmptyStateWidget.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace avsprism::ui {

EmptyStateWidget::EmptyStateWidget(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setObjectName(QStringLiteral("EmptyStateWorkspace"));

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(32, 32, 32, 32);
    outer->addStretch(1);

    card_ = new QFrame(this);
    card_->setObjectName(QStringLiteral("EmptyStateCard"));
    card_->setMaximumWidth(500);
    card_->setMinimumWidth(420);

    auto* card_lay = new QVBoxLayout(card_);
    card_lay->setContentsMargins(36, 36, 36, 32);
    card_lay->setSpacing(14);
    card_lay->setAlignment(Qt::AlignHCenter);

    logo_label_ = new QLabel(card_);
    logo_label_->setAlignment(Qt::AlignCenter);
    logo_label_->setPixmap(ThemeManager::makeAppIcon().pixmap(64, 64));
    card_lay->addWidget(logo_label_, 0, Qt::AlignHCenter);

    title_label_ = new QLabel(QStringLiteral("No Scripts Open"), card_);
    title_label_->setAlignment(Qt::AlignCenter);
    card_lay->addWidget(title_label_);

    subtitle_label_ = new QLabel(
        QStringLiteral("Create a new AviSynth+ script, open an existing file,\n"
                       "or drag and drop a .avs script onto this window."),
        card_);
    subtitle_label_->setAlignment(Qt::AlignCenter);
    subtitle_label_->setWordWrap(true);
    card_lay->addWidget(subtitle_label_);

    card_lay->addSpacing(6);

    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(10);
    btn_row->addStretch(1);

    btn_new_ = new QPushButton(QStringLiteral("New Script"), card_);
    btn_new_->setObjectName(QStringLiteral("EmptyNewScriptBtn"));
    btn_new_->setProperty("accent", true);
    btn_new_->setMinimumWidth(142);
    btn_new_->setMinimumHeight(34);
    btn_new_->setCursor(Qt::PointingHandCursor);
    connect(btn_new_, &QPushButton::clicked, this, &EmptyStateWidget::newScriptRequested);
    btn_row->addWidget(btn_new_);

    btn_open_ = new QPushButton(QStringLiteral("Open Script..."), card_);
    btn_open_->setObjectName(QStringLiteral("EmptyOpenScriptBtn"));
    btn_open_->setMinimumWidth(142);
    btn_open_->setMinimumHeight(34);
    btn_open_->setCursor(Qt::PointingHandCursor);
    connect(btn_open_, &QPushButton::clicked, this, &EmptyStateWidget::openScriptRequested);
    btn_row->addWidget(btn_open_);

    btn_row->addStretch(1);
    card_lay->addLayout(btn_row);

    card_lay->addSpacing(8);

    divider_ = new QFrame(card_);
    divider_->setFixedHeight(1);
    card_lay->addWidget(divider_);

    card_lay->addSpacing(4);

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 0);
    grid->setColumnStretch(2, 1);

    struct Hint {
        const char* keys;
        const char* desc;
    };
    constexpr Hint kHints[] = {
        {"Ctrl+N", "New Script"},
        {"Ctrl+O", "Open Script"},
        {"Ctrl+Shift+P", "Command Palette"},
        {"Ctrl+,", "Settings"},
    };
    for (int i = 0; i < 4; ++i) {
        auto* desc = new QLabel(QString::fromLatin1(kHints[i].desc), card_);
        desc->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto* key = new QLabel(QString::fromLatin1(kHints[i].keys), card_);
        key->setAlignment(Qt::AlignCenter);
        grid->addWidget(desc, i, 0, Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(key, i, 2, Qt::AlignLeft | Qt::AlignVCenter);
        hint_labels_.push_back(desc);
        keycap_labels_.push_back(key);
    }
    card_lay->addLayout(grid);

    auto* center_row = new QHBoxLayout();
    center_row->addStretch(1);
    center_row->addWidget(card_);
    center_row->addStretch(1);
    outer->addLayout(center_row);
    outer->addStretch(1);

    applyTheme(AppTheme::Dark);
}

void EmptyStateWidget::applyTheme(AppTheme theme) {
    const auto c = ThemeManager::colors(theme);
    setStyleSheet(QStringLiteral("#EmptyStateWorkspace { background: %1; }").arg(c.window_bg.name()));
    card_->setStyleSheet(
        QStringLiteral("#EmptyStateCard { background: %1; border: 1px solid %2; border-radius: 12px; }")
            .arg(c.panel_bg.name(), c.border.name()));
    title_label_->setStyleSheet(
        QStringLiteral("color: %1; font-size: 16pt; font-weight: 600; background: transparent;")
            .arg(c.text_primary.name()));
    subtitle_label_->setStyleSheet(
        QStringLiteral("color: %1; font-size: 9.5pt; background: transparent;")
            .arg(c.text_secondary.name()));
    divider_->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(c.border.name()));

    const QString hint_css =
        QStringLiteral("color: %1; font-size: 9pt; background: transparent;")
            .arg(c.text_muted.name());
    for (auto* lbl : hint_labels_) {
        lbl->setStyleSheet(hint_css);
    }

    const QString key_css =
        QStringLiteral("color: %1; background: %2; border: 1px solid %3; border-radius: 4px; "
                       "padding: 2px 8px; font-family: '%4', Consolas; font-size: 8.5pt; font-weight: 600;")
            .arg(c.text_primary.name(), c.control_bg.name(), c.border.name(),
                 ThemeManager::preferredMonoFontFamily());
    for (auto* lbl : keycap_labels_) {
        lbl->setStyleSheet(key_css);
    }
}

}  // namespace avsprism::ui
