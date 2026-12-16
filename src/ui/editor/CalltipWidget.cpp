#include "ui/editor/CalltipWidget.h"
#include "ui/Win11Dwm.h"
#include "ui/editor/EditorTheme.h"

#include <QGuiApplication>
#include <QLabel>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

CalltipWidget::CalltipWidget(QWidget* parent)
    : QFrame(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
    setObjectName(QStringLiteral("CalltipWidget"));
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    setMaximumWidth(580);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 8, 11, 8);
    layout->setSpacing(5);

    sig_label_ = new QLabel(this);
    sig_label_->setTextFormat(Qt::RichText);
    sig_label_->setWordWrap(true);
    layout->addWidget(sig_label_);

    doc_label_ = new QLabel(this);
    doc_label_->setWordWrap(true);
    doc_label_->hide();
    layout->addWidget(doc_label_);

    applyTheme(AppTheme::Dark);
}

void CalltipWidget::applyTheme(AppTheme theme) {
    theme_ = theme;
    const SyntaxPalette p = syntaxPaletteForTheme(theme);
    const QString mono = ThemeManager::preferredMonoFontFamily();
    setStyleSheet(QStringLiteral("QFrame#CalltipWidget { background: %1; border: 1px solid %2; }")
                      .arg(p.popup_bg.name(), p.popup_border.name()));
    sig_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; "
                       "font-family: '%2', Consolas, monospace; font-size: 9pt;")
            .arg(p.foreground.name(), mono));
    doc_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; font-size: 8.5pt;")
            .arg(p.popup_muted_fg.name()));
    if (isVisible()) {
        applyWin11PopupChrome(this, theme_ == AppTheme::Dark);
    }
}

void CalltipWidget::showCalltip(const engine::CalltipInfo& tip, const QPoint& global_top_anchor,
                                const QPoint& global_bottom_anchor, const QRect& avoid_rect) {
    const SyntaxPalette p = syntaxPaletteForTheme(theme_);
    QColor fn_color = p.internal_filter;
    if (tip.signature.source == avs::FunctionSource::Plugin) {
        fn_color = p.plugin_filter;
    } else if (tip.signature.source == avs::FunctionSource::AutoloadScript ||
               tip.signature.source == avs::FunctionSource::LocalScript) {
        fn_color = p.script_function;
    }

    QString html =
        QStringLiteral("<span style='color:%1; font-weight:700;'>%2</span>(")
            .arg(fn_color.name(), QString::fromUtf8(tip.signature.name).toHtmlEscaped());

    const auto& params = tip.signature.params;
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i > 0) {
            html += QStringLiteral(", ");
        }
        const QString ptext = QString::fromUtf8(params[i].formatDisplay()).toHtmlEscaped();
        if (static_cast<int>(i) == tip.active_param_index) {
            html +=
                QStringLiteral("<span style='color:%1; font-weight:700; text-decoration:underline;'>%2</span>")
                    .arg(p.caret.name(), ptext);
        } else {
            html += ptext;
        }
    }
    html += QStringLiteral(")");
    sig_label_->setText(html);

    QString doc_text;
    if (docs_ != nullptr) {
        if (const auto* fn_doc = docs_->find(tip.signature.name)) {
            if (tip.active_param_index >= 0 &&
                static_cast<std::size_t>(tip.active_param_index) < params.size()) {
                const auto& pname = params[static_cast<std::size_t>(tip.active_param_index)].name;
                if (!pname.empty()) {
                    if (const auto* pdoc = docs_->findParam(tip.signature.name, pname)) {
                        doc_text = QStringLiteral("%1: %2")
                                       .arg(QString::fromUtf8(pdoc->name),
                                            QString::fromUtf8(pdoc->description));
                        if (pdoc->min_value.has_value() && pdoc->max_value.has_value()) {
                            doc_text += QStringLiteral("  [%1 .. %2]")
                                            .arg(*pdoc->min_value)
                                            .arg(*pdoc->max_value);
                        }
                    }
                }
            }
            if (doc_text.isEmpty() && !fn_doc->summary.empty()) {
                doc_text = QString::fromUtf8(fn_doc->summary);
            }
        }
    }

    if (!doc_text.isEmpty()) {
        doc_label_->setText(doc_text);
        doc_label_->show();
    } else {
        doc_label_->hide();
    }

    adjustSize();
    const QScreen* screen = QGuiApplication::screenAt(global_top_anchor);
    if (screen == nullptr && parentWidget() != nullptr) {
        screen = parentWidget()->screen();
    }
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }

    QPoint pos(global_top_anchor.x(), global_top_anchor.y() - height() - 2);
    if (screen != nullptr) {
        const QRect avail = screen->availableGeometry();
        if (pos.y() < avail.top()) {
            pos.setY(global_bottom_anchor.y() + 2);
        }
        QRect candidate(pos, size());
        if (!avoid_rect.isNull() && candidate.intersects(avoid_rect)) {
            // Place cleanly alongside CompletionPopup instead of overlapping it
            const int right_x = avoid_rect.right() + 6;
            const int left_x = avoid_rect.left() - width() - 6;
            if (right_x + width() <= avail.right()) {
                pos = QPoint(right_x, avoid_rect.top());
            } else if (left_x >= avail.left()) {
                pos = QPoint(left_x, avoid_rect.top());
            } else {
                pos.setY(std::max(avail.top(), avoid_rect.top() - height() - 4));
            }
        }
        pos.setX(std::clamp(pos.x(), avail.left(), std::max(avail.left(), avail.right() - width())));
        pos.setY(std::clamp(pos.y(), avail.top(), std::max(avail.top(), avail.bottom() - height())));
    }
    move(pos);
    if (!isVisible()) {
        show();
        applyWin11PopupChrome(this, theme_ == AppTheme::Dark);
    }
}

void CalltipWidget::hideCalltip() {
    hide();
}

}  // namespace avsprism::ui
