#pragma once

#include "ui/ThemeManager.h"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QWidget>

#include <vector>

namespace avsprism::ui {

class EmptyStateWidget final : public QWidget {
    Q_OBJECT

public:
    explicit EmptyStateWidget(QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);

signals:
    void newScriptRequested();
    void openScriptRequested();

private:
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
