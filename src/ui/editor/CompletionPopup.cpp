#include "ui/editor/CompletionPopup.h"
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
                           QObject* parent = nullptr)
        : QStyledItemDelegate(parent), items_(items), theme_(theme) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return QSize(340, 26);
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
        }

        // Semantic kind badge pill
        const BadgeInfo badge = badgeForKind(item.kind, p);
        const QRect pill(r.left() + 8, r.top() + 4, 18, 18);
        QColor pill_bg = badge.color;
        pill_bg.setAlpha(40);
        painter->setPen(QPen(badge.color, 1.0));
        painter->setBrush(pill_bg);
        painter->drawRoundedRect(pill, 4.0, 4.0);

        QFont badge_font(QStringLiteral("Cascadia Code"), 8, QFont::Bold);
        painter->setFont(badge_font);
        painter->setPen(badge.color);
        painter->drawText(pill, Qt::AlignCenter, QString::fromLatin1(badge.letter));

        // Right-aligned origin text
        QFont origin_font = option.font;
        origin_font.setPointSizeF(8.5);
        const QString origin_str = QString::fromStdString(item.origin);
        const QFontMetrics origin_fm(origin_font);
        const int origin_w = origin_fm.horizontalAdvance(origin_str);
        const int right_limit = r.right() - origin_w - 16;

        painter->setFont(origin_font);
        painter->setPen(p.popup_muted_fg);
        painter->drawText(QRect(right_limit + 6, r.top(), origin_w + 4, r.height()),
                          Qt::AlignVCenter | Qt::AlignRight, origin_str);

        // Label with bold fuzzy-matched character highlights
        std::unordered_set<std::size_t> matched(item.match_positions.begin(),
                                                item.match_positions.end());
        QFont base_font(QStringLiteral("Cascadia Code"), 9);
        QFont bold_font = base_font;
        bold_font.setBold(true);

        int x = pill.right() + 9;
        const int y_baseline = r.top() + (r.height() + QFontMetrics(base_font).ascent() -
                                          QFontMetrics(base_font).descent()) / 2;

        for (std::size_t i = 0; i < item.label.size() && x < right_limit; ++i) {
            const QString ch = QString::fromLatin1(&item.label[i], 1);
            const bool is_match = matched.contains(i);
            painter->setFont(is_match ? bold_font : base_font);
            painter->setPen(is_match ? p.caret : p.foreground);
            painter->drawText(x, y_baseline, ch);
            x += QFontMetrics(is_match ? bold_font : base_font).horizontalAdvance(ch);
        }

        painter->restore();
    }

private:
    const std::vector<engine::CompletionItem>* items_ = nullptr;
    AppTheme* theme_ = nullptr;
};

}  // namespace

CompletionPopup::CompletionPopup(QWidget* parent)
    : QFrame(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFocusPolicy(Qt::NoFocus);
    setFixedWidth(440);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);

    list_ = new QListWidget(this);
    list_->setFocusPolicy(Qt::NoFocus);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setUniformItemSizes(true);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setItemDelegate(new CompletionItemDelegate(&items_, &theme_, list_));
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
    connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) { acceptCurrent(); });
    applyTheme(AppTheme::Dark);
}

void CompletionPopup::applyTheme(AppTheme theme) {
    theme_ = theme;
    const SyntaxPalette p = syntaxPaletteForTheme(theme);
    setStyleSheet(QStringLiteral(
                      "CompletionPopup { background: %1; border: 1px solid %2; border-radius: 6px; }"
                      "QListWidget { background: transparent; border: none; outline: none; }")
                      .arg(p.popup_bg.name(), p.popup_border.name()));
    detail_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; border-top: 1px solid %2; "
                       "font-family: 'Cascadia Code', Consolas, monospace; font-size: 9pt;")
            .arg(p.foreground.name(), p.popup_border.name()));
    doc_label_->setStyleSheet(
        QStringLiteral("background: transparent; color: %1; font-size: 8.5pt;")
            .arg(p.popup_muted_fg.name()));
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
        list_->addItem(QString::fromStdString(item.label));
    }
    list_->setCurrentRow(0);

    const int visible_rows = std::min<int>(static_cast<int>(items_.size()), 9);
    list_->setFixedHeight(visible_rows * 26 + 4);
    updateDetailFooter();
    adjustSize();

    QPoint pos = global_bottom_anchor;
    if (const QScreen* screen = QGuiApplication::screenAt(global_bottom_anchor)) {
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

void CompletionPopup::updateDetailFooter() {
    const auto* item = currentItem();
    if (item == nullptr) {
        detail_label_->clear();
        doc_label_->hide();
        return;
    }
    detail_label_->setText(QString::fromStdString(item->detail.empty() ? item->label : item->detail));

    if (docs_ != nullptr) {
        if (const auto* doc = docs_->find(item->label); doc != nullptr && !doc->summary.empty()) {
            doc_label_->setText(QString::fromStdString(doc->summary));
            doc_label_->show();
            return;
        }
    }
    doc_label_->hide();
}

}  // namespace avsprism::ui
