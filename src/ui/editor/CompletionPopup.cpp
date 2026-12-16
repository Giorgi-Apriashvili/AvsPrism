#include "ui/editor/CompletionPopup.h"
#include "ui/Win11Dwm.h"
#include "ui/editor/EditorTheme.h"

#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

struct BadgeInfo {
    const char* letter;
    QColor color;
};

BadgeInfo badgeForKind(engine::CompletionKind kind, const SyntaxPalette& p) noexcept {
    switch (kind) {
        case engine::CompletionKind::Plugin: return {"P", p.plugin_filter};
        case engine::CompletionKind::Internal: return {"I", p.internal_filter};
        case engine::CompletionKind::ScriptFunction: return {"F", p.script_function};
        case engine::CompletionKind::NamedParam: return {"a", p.slider_tag};
        case engine::CompletionKind::Variable: return {"v", p.number};
        case engine::CompletionKind::Keyword: return {"K", p.keyword};
        case engine::CompletionKind::FilePath: return {"D", p.string_lit};
        case engine::CompletionKind::Snippet: return {"S", p.slider_tag};
    }
    return {"I", p.internal_filter};
}

class CompletionItemDelegate final : public QStyledItemDelegate {
public:
    CompletionItemDelegate(const std::vector<engine::CompletionItem>* items, AppTheme* theme,
                           int* row_h, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), items_(items), theme_(theme), row_h_(row_h) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return QSize(420, row_h_ ? *row_h_ : 26);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        if (items_ == nullptr || index.row() < 0 ||
            static_cast<std::size_t>(index.row()) >= items_->size()) {
            return;
        }
        const auto& item = (*items_)[static_cast<std::size_t>(index.row())];
        const SyntaxPalette p = syntaxPaletteForTheme(*theme_);
        const bool selected = (option.state & QStyle::State_Selected) != 0;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRect r = option.rect;
        if (selected) {
            painter->fillRect(r, p.popup_selected_bg);
            painter->fillRect(QRect(r.left(), r.top() + 2, 2, r.height() - 4), p.caret);
        }

        // Semantic kind badge pill
        const BadgeInfo badge = badgeForKind(item.kind, p);
        const int pill_sz = std::max(18, r.height() - 8);
        const QRect pill(r.left() + 8, r.top() + (r.height() - pill_sz) / 2, pill_sz, pill_sz);
        QColor pill_bg = badge.color;
        pill_bg.setAlpha(42);
        painter->setPen(QPen(badge.color, 1.0));
        painter->setBrush(pill_bg);
        painter->drawRoundedRect(pill, 4.0, 4.0);

        QFont badge_font = ThemeManager::makeMonoFont(8.0);
        badge_font.setBold(true);
        painter->setFont(badge_font);
        painter->setPen(badge.color);
        painter->drawText(pill, Qt::AlignCenter, QString::fromLatin1(badge.letter));

        // Right-aligned origin text
        QFont origin_font = option.font;
        origin_font.setPointSizeF(8.5);
        const QString origin_str = QString::fromUtf8(item.origin);
        const QFontMetrics origin_fm(origin_font);
        const int origin_w = origin_fm.horizontalAdvance(origin_str);
        const int right_limit = r.right() - origin_w - 16;

        painter->setFont(origin_font);
        painter->setPen(p.popup_muted_fg);
        painter->drawText(QRect(right_limit + 6, r.top(), origin_w + 4, r.height()),
                          Qt::AlignVCenter | Qt::AlignRight, origin_str);

        // UTF-8 safe label rendering with bold fuzzy-match highlights
        std::unordered_set<std::size_t> matched(item.match_positions.begin(),
                                                item.match_positions.end());
        QFont base_font = ThemeManager::makeMonoFont(9.5);
        QFont bold_font = base_font;
        bold_font.setBold(true);
        const QFontMetrics base_fm(base_font);
        const QFontMetrics bold_fm(bold_font);

        int x = pill.right() + 9;
        const int y_baseline = r.top() + (r.height() + base_fm.ascent() - base_fm.descent()) / 2;

        std::size_t byte_idx = 0;
        while (byte_idx < item.label.size() && x < right_limit) {
            const auto lead = static_cast<unsigned char>(item.label[byte_idx]);
            std::size_t cp_len = 1;
            if ((lead & 0xE0) == 0xC0) cp_len = 2;
            else if ((lead & 0xF0) == 0xE0) cp_len = 3;
            else if ((lead & 0xF8) == 0xF0) cp_len = 4;
            cp_len = std::min(cp_len, item.label.size() - byte_idx);

            const QString glyph = QString::fromUtf8(item.label.data() + byte_idx,
                                                    static_cast<qsizetype>(cp_len));
            const bool is_match = matched.contains(byte_idx);
            painter->setFont(is_match ? bold_font : base_font);
            painter->setPen(is_match ? p.caret : p.foreground);
            painter->drawText(x, y_baseline, glyph);
            x += (is_match ? bold_fm : base_fm).horizontalAdvance(glyph);
            byte_idx += cp_len;
        }

        painter->restore();
    }

private:
    const std::vector<engine::CompletionItem>* items_ = nullptr;
    AppTheme* theme_ = nullptr;
    int* row_h_ = nullptr;
};

}  // namespace

CompletionPopup::CompletionPopup(QWidget* parent)
    : QFrame(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
    setObjectName(QStringLiteral("CompletionPopup"));
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);

    const QFontMetrics fm(ThemeManager::makeMonoFont(9.5));
    row_height_ = std::max(26, fm.height() + 10);
    setFixedWidth(460);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);

    list_ = new QListWidget(this);
    list_->setFocusPolicy(Qt::NoFocus);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setUniformItemSizes(true);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setItemDelegate(new CompletionItemDelegate(&items_, &theme_, &row_height_, list_));
    layout->addWidget(list_);

    detail_label_ = new QLabel(this);
    detail_label_->setWordWrap(true);
    detail_label_->setContentsMargins(10, 6, 10, 4);
    layout->addWidget(detail_label_);

    doc_label_ = new QLabel(this);
    doc_label_->setWordWrap(true);
    doc_label_->setContentsMargins(10, 0, 10, 6);
    doc_label_->hide();
    layout->addWidget(doc_label_);

    connect(list_, &QListWidget::currentRowChanged, this, [this](int) { updateDetailFooter(); });
    connect(list_, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem*) { acceptCurrent(); });
    applyTheme(AppTheme::Dark);
}

void CompletionPopup::applyTheme(AppTheme theme) {
    theme_ = theme;
    const SyntaxPalette p = syntaxPaletteForTheme(theme);
    const QString mono = ThemeManager::preferredMonoFontFamily();
    setStyleSheet(QStringLiteral(
                      "QFrame#CompletionPopup { background: %1; border: 1px solid %2; }"
                      "QListWidget { background: transparent; border: none; outline: none; }")
                      .arg(p.popup_bg.name(), p.popup_border.name()));
    detail_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; border-top: 1px solid %2; "
                       "font-family: '%3', Consolas, monospace; font-size: 9pt;")
            .arg(p.foreground.name(), p.popup_border.name(), mono));
    doc_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; font-size: 8.5pt;")
            .arg(p.popup_muted_fg.name()));
    if (isVisible()) {
        applyWin11PopupChrome(this, theme_ == AppTheme::Dark);
    }
    list_->viewport()->update();
}

void CompletionPopup::showCompletions(const std::vector<engine::CompletionItem>& items,
                                      const QPoint& global_bottom_anchor,
                                      const QPoint& global_top_anchor) {
    if (items.empty()) {
        hidePopup();
        return;
    }
    items_ = items;
    list_->clear();
    for (const auto& item : items_) {
        list_->addItem(QString::fromUtf8(item.label));
    }
    list_->setCurrentRow(0);

    const int visible_rows = std::min<int>(static_cast<int>(items_.size()), 9);
    list_->setFixedHeight(visible_rows * row_height_ + 4);
    updateDetailFooter();
    adjustSize();

    QPoint pos = global_bottom_anchor;
    const QScreen* screen = QGuiApplication::screenAt(global_bottom_anchor);
    if (screen == nullptr && parentWidget() != nullptr) {
        screen = parentWidget()->screen();
    }
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen != nullptr) {
        const QRect avail = screen->availableGeometry();
        if (pos.x() + width() > avail.right()) {
            pos.setX(std::max(avail.left(), avail.right() - width()));
        }
        if (pos.y() + height() > avail.bottom()) {
            pos.setY(std::max(avail.top(), global_top_anchor.y() - height()));
        }
    }
    move(pos);
    if (!isVisible()) {
        show();
        applyWin11PopupChrome(this, theme_ == AppTheme::Dark);
    }
}

void CompletionPopup::hidePopup() {
    hide();
    items_.clear();
}

void CompletionPopup::selectNext() {
    if (list_->count() == 0) {
        return;
    }
    list_->setCurrentRow((list_->currentRow() + 1) % list_->count());
}

void CompletionPopup::selectPrevious() {
    if (list_->count() == 0) {
        return;
    }
    list_->setCurrentRow((list_->currentRow() - 1 + list_->count()) % list_->count());
}

void CompletionPopup::pageDown() {
    if (list_->count() == 0) {
        return;
    }
    list_->setCurrentRow(std::min(list_->count() - 1, list_->currentRow() + 8));
}

void CompletionPopup::pageUp() {
    if (list_->count() == 0) {
        return;
    }
    list_->setCurrentRow(std::max(0, list_->currentRow() - 8));
}

bool CompletionPopup::acceptCurrent() {
    const auto* item = currentItem();
    if (item == nullptr) {
        return false;
    }
    const auto copy = *item;
    hidePopup();
    emit itemAccepted(copy);
    return true;
}

const engine::CompletionItem* CompletionPopup::currentItem() const noexcept {
    const int row = list_->currentRow();
    if (row < 0 || static_cast<std::size_t>(row) >= items_.size()) {
        return nullptr;
    }
    return &items_[static_cast<std::size_t>(row)];
}

bool CompletionPopup::ownsNativeHwnd(void* hwnd) const noexcept {
#ifdef _WIN32
    if (hwnd == nullptr || !isVisible()) {
        return false;
    }
    const auto target = static_cast<HWND>(hwnd);
    const auto self = reinterpret_cast<HWND>(winId());
    return target == self || IsChild(self, target) != 0;
#else
    (void)hwnd;
    return false;
#endif
}

bool CompletionPopup::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef _WIN32
    if (eventType == "windows_generic_MSG" && message != nullptr) {
        const auto* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_MOUSEACTIVATE) {
            if (result != nullptr) {
                *result = MA_NOACTIVATE;
            }
            return true;
        }
    }
#endif
    return QFrame::nativeEvent(eventType, message, result);
}

void CompletionPopup::updateDetailFooter() {
    const auto* item = currentItem();
    if (item == nullptr) {
        detail_label_->clear();
        doc_label_->hide();
        return;
    }
    detail_label_->setText(
        QString::fromUtf8(item->detail.empty() ? item->label : item->detail));

    QString doc_txt;
    if (docs_ != nullptr) {
        if (item->kind == engine::CompletionKind::NamedParam && !item->label.empty()) {
            std::string_view pname = item->label;
            if (pname.ends_with('=')) {
                pname.remove_suffix(1);
            }
            std::string_view callee = item->origin;
            if (const auto sp = callee.find(' '); sp != std::string_view::npos) {
                callee = callee.substr(0, sp);
            }
            if (const auto* pd = docs_->findParam(callee, pname)) {
                doc_txt = QString::fromUtf8(pd->description);
                if (pd->min_value.has_value() && pd->max_value.has_value()) {
                    doc_txt += QStringLiteral("  [%1 .. %2]").arg(*pd->min_value).arg(*pd->max_value);
                }
            }
        } else if (const auto* doc = docs_->find(item->label); doc != nullptr && !doc->summary.empty()) {
            doc_txt = QString::fromUtf8(doc->summary);
        }
    }

    if (!doc_txt.isEmpty()) {
        doc_label_->setText(doc_txt);
        doc_label_->show();
    } else {
        doc_label_->hide();
    }
    adjustSize();
}

}  // namespace avsprism::ui
