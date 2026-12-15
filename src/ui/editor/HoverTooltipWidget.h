#pragma once

#include "engine/SymbolNavigator.h"
#include "ui/ThemeManager.h"

#include <QFrame>
#include <QPoint>
#include <QString>

class QLabel;

namespace avsprism::ui {

class HoverTooltipWidget final : public QFrame {
    Q_OBJECT

public:
    explicit HoverTooltipWidget(QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);

    void showHover(const engine::HoverInfo& info, const QPoint& global_top_anchor,
                   const QPoint& global_bottom_anchor = {});
    void showDiagnostic(const QString& message, const QPoint& global_top_anchor,
                        const QPoint& global_bottom_anchor = {});
    void hideHover();

    [[nodiscard]] QString badgeText() const;
    [[nodiscard]] QString signaturePlainText() const;
    [[nodiscard]] QString summaryText() const;
    [[nodiscard]] QString paramsPlainText() const;
    [[nodiscard]] QString footerText() const;

private:
    void styleBadge(const QColor& accent);
    void positionAndShow(const QPoint& global_top_anchor, const QPoint& global_bottom_anchor);

    QLabel* badge_label_ = nullptr;
    QLabel* sig_label_ = nullptr;
    QFrame* divider_ = nullptr;
    QLabel* summary_label_ = nullptr;
    QLabel* params_label_ = nullptr;
    QLabel* footer_label_ = nullptr;
    AppTheme theme_ = AppTheme::Dark;
    QColor last_badge_accent_;
};

}  // namespace avsprism::ui
