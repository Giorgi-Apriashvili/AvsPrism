#include "ui/ToolDrawer.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace avsprism::ui {

namespace {

constexpr std::string_view kCloseSvg =
    "<line x1='18' y1='6' x2='6' y2='18'/><line x1='6' y1='6' x2='18' y2='18'/>";

}  // namespace

ToolDrawer::ToolDrawer(QWidget* parent) : QWidget(parent) {
    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Collapsible Drawer Content
    drawer_frame_ = new QFrame(this);
    drawer_frame_->setObjectName(QStringLiteral("ToolDrawer"));
    drawer_frame_->setMinimumWidth(290);
    drawer_frame_->setMaximumWidth(420);
    drawer_frame_->setFixedWidth(330);

    auto* drawer_lay = new QVBoxLayout(drawer_frame_);
    drawer_lay->setContentsMargins(0, 0, 0, 0);
    drawer_lay->setSpacing(0);

    auto* header = new QFrame(drawer_frame_);
    header->setObjectName(QStringLiteral("DrawerHeader"));
    header->setFixedHeight(34);
    auto* hlay = new QHBoxLayout(header);
    hlay->setContentsMargins(12, 0, 6, 0);
    hlay->setSpacing(6);

    header_label_ = new QLabel(header);
    header_label_->setStyleSheet(
        QStringLiteral("font-weight: 700; font-size: 8.5pt; letter-spacing: 0.7px;"));
    hlay->addWidget(header_label_, 1);

    close_btn_ = new QToolButton(header);
    close_btn_->setProperty("iconOnly", true);
    close_btn_->setFixedSize(24, 24);
    close_btn_->setToolTip(QStringLiteral("Collapse Tool Drawer (Ctrl+\\)"));
    connect(close_btn_, &QToolButton::clicked, this, &ToolDrawer::collapse);
    hlay->addWidget(close_btn_);

    stack_ = new QStackedWidget(drawer_frame_);
    drawer_lay->addWidget(header);
    drawer_lay->addWidget(stack_, 1);
    drawer_frame_->hide();

    // Right-Edge Activity Icon Rail (44px)
    rail_frame_ = new QFrame(this);
    rail_frame_->setObjectName(QStringLiteral("ToolRail"));
    rail_frame_->setFixedWidth(44);

    rail_layout_ = new QVBoxLayout(rail_frame_);
    rail_layout_->setContentsMargins(4, 8, 4, 8);
    rail_layout_->setSpacing(6);
    rail_layout_->addStretch(1);

    root->addWidget(drawer_frame_);
    root->addWidget(rail_frame_);

    applyTheme(AppTheme::Dark);
}

int ToolDrawer::addPage(const QString& title, const QString& tooltip, std::string_view icon_svg,
                        QWidget* page_widget) {
    const int idx = stack_->addWidget(page_widget);

    auto* btn = new QToolButton(rail_frame_);
    btn->setProperty("iconOnly", true);
    btn->setCheckable(true);
    btn->setFixedSize(34, 34);
    btn->setIconSize(QSize(18, 18));
    btn->setToolTip(tooltip);
    connect(btn, &QToolButton::clicked, this, [this, idx]() { togglePage(idx); });

    // Insert above trailing stretch
    rail_layout_->insertWidget(rail_layout_->count() - 1, btn, 0, Qt::AlignHCenter);

    pages_.push_back(PageMeta{title, icon_svg, btn, false});
    updateRailIcons();
    return idx;
}

void ToolDrawer::openPage(int index) {
    if (index < 0 || index >= static_cast<int>(pages_.size())) {
        return;
    }
    current_index_ = index;
    expanded_ = true;
    stack_->setCurrentIndex(index);
    header_label_->setText(pages_[static_cast<std::size_t>(index)].title.toUpper());
    drawer_frame_->show();
    updateRailIcons();
    emit expandedChanged(true);
}

void ToolDrawer::togglePage(int index) {
    if (expanded_ && current_index_ == index) {
        collapse();
    } else {
        openPage(index);
    }
}

void ToolDrawer::collapse() {
    expanded_ = false;
    drawer_frame_->hide();
    updateRailIcons();
    emit expandedChanged(false);
}

void ToolDrawer::toggleCollapsed() {
    if (expanded_) {
        collapse();
    } else {
        openPage(current_index_ >= 0 ? current_index_ : 0);
    }
}

void ToolDrawer::setPageAlertBadge(int index, bool has_alert) {
    if (index < 0 || index >= static_cast<int>(pages_.size())) {
        return;
    }
    if (pages_[static_cast<std::size_t>(index)].has_alert != has_alert) {
        pages_[static_cast<std::size_t>(index)].has_alert = has_alert;
        updateRailIcons();
    }
}

void ToolDrawer::applyTheme(AppTheme theme) {
    theme_ = theme;
    const auto c = ThemeManager::colors(theme);
    close_btn_->setIcon(ThemeManager::makeSvgIcon(kCloseSvg, c.text_secondary, 14));
    updateRailIcons();
}

void ToolDrawer::updateRailIcons() {
    const auto c = ThemeManager::colors(theme_);
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        const bool active = expanded_ && (static_cast<int>(i) == current_index_);
        auto& meta = pages_[i];
        meta.rail_btn->setChecked(active);
        const QColor col = meta.has_alert ? c.error : (active ? c.accent : c.text_muted);
        meta.rail_btn->setIcon(ThemeManager::makeSvgIcon(meta.icon_svg, col, 18));
    }
}

}  // namespace avsprism::ui
