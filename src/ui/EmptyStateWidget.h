#pragma once

#include "ui/ThemeManager.h"

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QStringList>
#include <QWidget>

#include <vector>

namespace avsprism::ui {

class EmptyStateWidget final : public QWidget {
    Q_OBJECT

public:
    explicit EmptyStateWidget(QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void setDragHover(bool hovering);
    [[nodiscard]] bool isDragHovered() const noexcept { return drag_hovered_; }

signals:
    void newScriptRequested();
    void openScriptRequested();
    void filesDropped(const QStringList& paths);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void updateCardStyle();

    AppTheme theme_ = AppTheme::Dark;
    bool drag_hovered_ = false;
    QFrame* card_ = nullptr;
    QLabel* logo_label_ = nullptr;
    QLabel* title_label_ = nullptr;
    QLabel* subtitle_label_ = nullptr;
    QPushButton* btn_new_ = nullptr;
    QPushButton* btn_open_ = nullptr;
    QFrame* divider_ = nullptr;
    std::vector<QLabel*> keycap_labels_;
    std::vector<QLabel*> hint_labels_;
};

}  // namespace avsprism::ui
