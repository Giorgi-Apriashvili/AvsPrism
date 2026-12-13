#pragma once

#include "ui/ThemeManager.h"

#include <QFrame>
#include <QString>
#include <QWidget>

#include <string_view>
#include <vector>

class QLabel;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

namespace avsprism::ui {

// VS Code / DaVinci Resolve-style collapsible right-hand Activity Rail + Tool Drawer.
// Eliminates clunky stacked QDockWidget titlebars and truncated tab labels.
class ToolDrawer final : public QWidget {
    Q_OBJECT

public:
    explicit ToolDrawer(QWidget* parent = nullptr);

    int addPage(const QString& title, const QString& tooltip, std::string_view icon_svg,
                QWidget* page_widget);

    void openPage(int index);
    void togglePage(int index);
    void collapse();
    void toggleCollapsed();

    [[nodiscard]] bool isExpanded() const noexcept { return expanded_; }
    [[nodiscard]] int currentPage() const noexcept { return current_index_; }

    void setPageAlertBadge(int index, bool has_alert);
    void applyTheme(AppTheme theme);

signals:
    void expandedChanged(bool expanded);

private:
    struct PageMeta {
        QString title;
        std::string_view icon_svg;
        QToolButton* rail_btn = nullptr;
        bool has_alert = false;
    };

    void updateRailIcons();

    QFrame* drawer_frame_ = nullptr;
    QLabel* header_label_ = nullptr;
    QToolButton* close_btn_ = nullptr;
    QStackedWidget* stack_ = nullptr;

    QFrame* rail_frame_ = nullptr;
    QVBoxLayout* rail_layout_ = nullptr;

    std::vector<PageMeta> pages_;
    int current_index_ = -1;
    bool expanded_ = false;
    AppTheme theme_ = AppTheme::Dark;
};

}  // namespace avsprism::ui
