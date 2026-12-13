#pragma once

#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "ui/ThemeManager.h"

#include <QFrame>
#include <QPoint>
#include <QRect>

class QLabel;

namespace avsprism::ui {

class CalltipWidget final : public QFrame {
    Q_OBJECT

public:
    explicit CalltipWidget(QWidget* parent = nullptr);

    void setFunctionDocs(const engine::FunctionDocs* docs) noexcept { docs_ = docs; }
    void applyTheme(AppTheme theme);

    void showCalltip(const engine::CalltipInfo& tip, const QPoint& global_top_anchor,
                     const QPoint& global_bottom_anchor = {}, const QRect& avoid_rect = {});
    void hideCalltip();

private:
    QLabel* sig_label_ = nullptr;
    QLabel* doc_label_ = nullptr;
    const engine::FunctionDocs* docs_ = nullptr;
    AppTheme theme_ = AppTheme::Dark;
};

}  // namespace avsprism::ui
