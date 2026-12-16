#include "ui/editor/HoverTooltipWidget.h"
#include "ui/Win11Dwm.h"
#include "ui/editor/EditorTheme.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QScreen>
#include <QTextDocument>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

namespace {

QColor accentForKind(engine::SymbolKind kind, const SyntaxPalette& p) noexcept {
    switch (kind) {
        case engine::SymbolKind::InternalFilter: return p.internal_filter;
        case engine::SymbolKind::PluginFilter: return p.plugin_filter;
        case engine::SymbolKind::LocalFunction:
        case engine::SymbolKind::ImportedFunction:
        case engine::SymbolKind::AutoloadAvsiFunction: return p.script_function;
        case engine::SymbolKind::LocalVariable:
        case engine::SymbolKind::ImportedGlobalVariable: return p.slider_tag;
        case engine::SymbolKind::ImportFile: return p.string_lit;
    }
    return p.caret;
}

QString plainFromHtml(const QString& html) {
    QTextDocument doc;
    doc.setHtml(html);
    return doc.toPlainText();
}

}  // namespace

HoverTooltipWidget::HoverTooltipWidget(QWidget* parent)
    : QFrame(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
    setObjectName(QStringLiteral("HoverTooltipWidget"));
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    setMaximumWidth(540);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 9, 12, 9);
    root->setSpacing(6);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);

    badge_label_ = new QLabel(this);
    badge_label_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    header->addWidget(badge_label_, 0, Qt::AlignTop);

    sig_label_ = new QLabel(this);
    sig_label_->setTextFormat(Qt::RichText);
    sig_label_->setWordWrap(true);
    header->addWidget(sig_label_, 1, Qt::AlignVCenter);
    root->addLayout(header);

    divider_ = new QFrame(this);
    divider_->setFrameShape(QFrame::HLine);
    divider_->setFixedHeight(1);
    root->addWidget(divider_);

    summary_label_ = new QLabel(this);
    summary_label_->setWordWrap(true);
    summary_label_->hide();
    root->addWidget(summary_label_);

    params_label_ = new QLabel(this);
    params_label_->setTextFormat(Qt::RichText);
    params_label_->setWordWrap(true);
    params_label_->setContentsMargins(0, 0, 0, 3);
    params_label_->hide();
    root->addWidget(params_label_);

    footer_label_ = new QLabel(this);
    footer_label_->setWordWrap(true);
    footer_label_->hide();
    root->addWidget(footer_label_);

    applyTheme(AppTheme::Dark);
}

void HoverTooltipWidget::styleBadge(const QColor& accent) {
    last_badge_accent_ = accent;
    const bool dark = (theme_ == AppTheme::Dark);
    const QColor bg = dark ? QColor(accent.red(), accent.green(), accent.blue(), 42)
                           : QColor(accent.red(), accent.green(), accent.blue(), 30);
    const QColor border = dark ? QColor(accent.red(), accent.green(), accent.blue(), 110)
                               : QColor(accent.red(), accent.green(), accent.blue(), 95);
    badge_label_->setStyleSheet(
        QStringLiteral("background: rgba(%1,%2,%3,%4); color: %5; "
                       "border: 1px solid rgba(%6,%7,%8,%9); border-radius: 4px; "
                       "padding: 1px 6px; font-size: 7.5pt; font-weight: 700;")
            .arg(bg.red()).arg(bg.green()).arg(bg.blue()).arg(bg.alpha())
            .arg(accent.name())
            .arg(border.red()).arg(border.green()).arg(border.blue()).arg(border.alpha()));
}

void HoverTooltipWidget::applyTheme(AppTheme theme) {
    theme_ = theme;
    const SyntaxPalette p = syntaxPaletteForTheme(theme);
    const QString mono = ThemeManager::preferredMonoFontFamily();
    setStyleSheet(QStringLiteral("QFrame#HoverTooltipWidget { background: %1; border: 1px solid %2; }")
                      .arg(p.popup_bg.name(), p.popup_border.name()));
    sig_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; padding-bottom: 1px; "
                       "font-family: '%2', Consolas, monospace; font-size: 9pt;")
            .arg(p.foreground.name(), mono));
    divider_->setStyleSheet(
        QStringLiteral("background: %1; border: none;").arg(p.popup_border.name()));
    summary_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; font-size: 8.5pt; padding-bottom: 1px;")
            .arg(p.foreground.name()));
    params_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; font-size: 8.2pt; padding-bottom: 2px;")
            .arg(p.popup_muted_fg.name()));
    footer_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; font-size: 8pt; padding-bottom: 1px;")
            .arg(p.popup_muted_fg.name()));
    styleBadge(last_badge_accent_.isValid() ? last_badge_accent_ : p.caret);
    if (isVisible()) {
        applyWin11PopupChrome(this, theme_ == AppTheme::Dark);
    }
}

void HoverTooltipWidget::showHover(const engine::HoverInfo& info, const QPoint& global_top_anchor,
                                   const QPoint& global_bottom_anchor) {
    const SyntaxPalette p = syntaxPaletteForTheme(theme_);
    const QColor accent = accentForKind(info.kind, p);
    badge_label_->setText(QString::fromUtf8(info.badge));
    styleBadge(accent);

    // Build syntax-colored header signature using <font color> (immune to QSS overrides)
    QString sig_html;
    if (!info.signature.name.empty()) {
        sig_html = QStringLiteral("<font color='%1'><b>%2</b></font>(")
                       .arg(accent.name(), QString::fromUtf8(info.signature.name).toHtmlEscaped());
        for (std::size_t i = 0; i < info.signature.params.size(); ++i) {
            if (i > 0) {
                sig_html += QStringLiteral(", ");
            }
            const auto& prm = info.signature.params[i];
            const QString type_s =
                QString::fromUtf8(avs::paramTypeName(prm.type)).toHtmlEscaped();
            sig_html += QStringLiteral("<font color='%1'>%2</font>")
                            .arg(p.keyword.name(), type_s);
            if (!prm.name.empty()) {
                const QString n_s = QString::fromUtf8(prm.name).toHtmlEscaped();
                sig_html += prm.is_named
                                ? QStringLiteral(" <font color='%1'>\"%2\"</font>")
                                      .arg(p.foreground.name(), n_s)
                                : QStringLiteral(" %1").arg(n_s);
            }
            if (prm.arity == avs::ParamArity::ZeroOrMore) {
                sig_html += QStringLiteral("...");
            } else if (prm.arity == avs::ParamArity::OneOrMore) {
                sig_html += QStringLiteral("+");
            }
        }
        sig_html += QStringLiteral(")");
    } else {
        sig_html = QStringLiteral("<font color='%1'><b>%2</b></font>")
                       .arg(accent.name(), QString::fromUtf8(info.signature_text).toHtmlEscaped());
    }
    sig_label_->setText(sig_html);

    const QString summary = QString::fromUtf8(info.summary).trimmed();
    if (!summary.isEmpty()) {
        summary_label_->setText(summary);
        summary_label_->show();
    } else {
        summary_label_->clear();
        summary_label_->hide();
    }

    // Build documented parameter lines (capped to keep popup compact & crisp)
    QStringList param_rows;
    int documented_total = 0;
    constexpr int kMaxParamRows = 6;
    for (const auto& prm : info.params) {
        if (prm.name.empty()) {
            continue;
        }
        if (prm.description.empty() && prm.range_text.empty() && prm.default_value.empty()) {
            continue;
        }
        ++documented_total;
        if (param_rows.size() >= kMaxParamRows) {
            continue;
        }
        QString meta = QString::fromUtf8(prm.type_display).toHtmlEscaped();
        if (!prm.default_value.empty()) {
            meta += QStringLiteral(" = %1")
                        .arg(QString::fromUtf8(prm.default_value).toHtmlEscaped());
        }
        if (!prm.range_text.empty()) {
            meta += QStringLiteral(", %1").arg(QString::fromUtf8(prm.range_text).toHtmlEscaped());
        }
        QString row = QStringLiteral("<font color='%1'><b>%2</b></font> (%3)")
                          .arg(p.caret.name(), QString::fromUtf8(prm.name).toHtmlEscaped(), meta);
        if (!prm.description.empty()) {
            row += QStringLiteral(" \u2014 <font color='%1'>%2</font>")
                       .arg(p.foreground.name(),
                            QString::fromUtf8(prm.description).toHtmlEscaped());
        }
        param_rows.push_back(row);
    }
    if (documented_total > kMaxParamRows) {
        param_rows.push_back(
            QStringLiteral("+%1 more parameters...").arg(documented_total - kMaxParamRows));
    }
    if (!param_rows.isEmpty()) {
        params_label_->setText(param_rows.join(QStringLiteral("<br/>")));
        params_label_->show();
    } else {
        params_label_->clear();
        params_label_->hide();
    }

    const QString footer = QString::fromUtf8(info.location_text).trimmed();
    if (!footer.isEmpty()) {
        footer_label_->setText(footer);
        footer_label_->show();
    } else {
        footer_label_->clear();
        footer_label_->hide();
    }

    divider_->setVisible(!summary.isEmpty() || !param_rows.isEmpty() || !footer.isEmpty());
    positionAndShow(global_top_anchor, global_bottom_anchor);
}

void HoverTooltipWidget::showDiagnostic(const QString& message, const QPoint& global_top_anchor,
                                        const QPoint& global_bottom_anchor) {
    const SyntaxPalette p = syntaxPaletteForTheme(theme_);
    badge_label_->setText(QStringLiteral("Error"));
    styleBadge(p.error);
    sig_label_->setText(QStringLiteral("<font color='%1'><b>Script Diagnostic</b></font>")
                            .arg(p.error.name()));
    summary_label_->setText(message.trimmed());
    summary_label_->show();
    params_label_->clear();
    params_label_->hide();
    footer_label_->setText(QStringLiteral("AviSynth+ runtime / syntax error"));
    footer_label_->show();
    divider_->show();
    positionAndShow(global_top_anchor, global_bottom_anchor);
}

void HoverTooltipWidget::positionAndShow(const QPoint& global_top_anchor,
                                         const QPoint& global_bottom_anchor) {
    ensurePolished();
    auto naturalWidth = [](QLabel* lbl) -> int {
        if (lbl->isHidden() || lbl->text().isEmpty()) {
            return 0;
        }
        lbl->setWordWrap(false);
        const int w = lbl->sizeHint().width();
        lbl->setWordWrap(true);
        return w;
    };

    constexpr int kMinWidth = 240;
    constexpr int kMaxWidth = 540;
    const QMargins m = layout()->contentsMargins();
    const int pad_x = m.left() + m.right() + 8;
    const int header_w = badge_label_->sizeHint().width() + 10 + naturalWidth(sig_label_) + pad_x;
    const int body_w = std::max({naturalWidth(summary_label_), naturalWidth(params_label_),
                                 naturalWidth(footer_label_)}) +
                       pad_x;
    const int target_w = std::clamp(std::max(header_w, body_w), kMinWidth, kMaxWidth);

    setMinimumSize(0, 0);
    setMaximumSize(kMaxWidth, QWIDGETSIZE_MAX);
    setFixedWidth(target_w);
    layout()->invalidate();
    layout()->activate();
    const int target_h = layout()->hasHeightForWidth()
                             ? layout()->heightForWidth(target_w)
                             : layout()->sizeHint().height();
    setFixedHeight(std::max(1, target_h + 2));
    resize(target_w, std::max(1, target_h + 2));

    const QScreen* screen = QGuiApplication::screenAt(global_top_anchor);
    if (screen == nullptr && parentWidget() != nullptr) {
        screen = parentWidget()->screen();
    }
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }

    const QPoint bottom = global_bottom_anchor.isNull()
                              ? QPoint(global_top_anchor.x(), global_top_anchor.y() + 20)
                              : global_bottom_anchor;
    QPoint pos(global_top_anchor.x(), global_top_anchor.y() - height() - 6);
    if (screen != nullptr) {
        const QRect avail = screen->availableGeometry();
        if (pos.y() < avail.top() + 4) {
            pos.setY(bottom.y() + 6);
        }
        pos.setX(std::clamp(pos.x(), avail.left() + 4,
                            std::max(avail.left() + 4, avail.right() - width() - 4)));
        pos.setY(std::clamp(pos.y(), avail.top() + 4,
                            std::max(avail.top() + 4, avail.bottom() - height() - 4)));
    }
    move(pos);
    if (!isVisible()) {
        show();
        applyWin11PopupChrome(this, theme_ == AppTheme::Dark);
    }
}

void HoverTooltipWidget::hideHover() {
    hide();
}

QString HoverTooltipWidget::badgeText() const { return badge_label_->text(); }
QString HoverTooltipWidget::signaturePlainText() const { return plainFromHtml(sig_label_->text()); }
QString HoverTooltipWidget::summaryText() const { return summary_label_->text(); }
QString HoverTooltipWidget::paramsPlainText() const { return plainFromHtml(params_label_->text()); }
QString HoverTooltipWidget::footerText() const { return footer_label_->text(); }

}  // namespace avsprism::ui
