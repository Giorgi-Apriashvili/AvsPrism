#include "ui/panels/CommandPalette.h"
#include "engine/AutocompleteEngine.h"
#include "ui/Win11Dwm.h"

#include <QAction>
#include <QEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace avsprism::ui {

namespace {

constexpr int kShortcutRole = Qt::UserRole + 1;

class CommandItemDelegate final : public QStyledItemDelegate {
public:
    explicit CommandItemDelegate(AppTheme theme, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), theme_(theme) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return QSize(520, 30);
    }

    void paint(QPainter* p, const QStyleOptionViewItem& opt,
               const QModelIndex& idx) const override {
        const auto c = ThemeManager::colors(theme_);
        const bool sel = (opt.state & QStyle::State_Selected) != 0;
        const QRect r = opt.rect;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        if (sel) {
            p->setPen(Qt::NoPen);
            p->setBrush(c.control_hover);
            p->drawRoundedRect(r.adjusted(2, 1, -2, -1), 5.0, 5.0);
            p->setBrush(c.accent);
            p->drawRoundedRect(QRect(r.left() + 2, r.top() + 5, 2, r.height() - 10), 1.0, 1.0);
        }

        const QString title = idx.data(Qt::DisplayRole).toString();
        const QString shortcut = idx.data(kShortcutRole).toString();

        int right_edge = r.right() - 10;
        if (!shortcut.isEmpty()) {
            QFont sc_font = ThemeManager::makeMonoFont(8.0);
            const QFontMetrics fm(sc_font);
            const int pill_w = fm.horizontalAdvance(shortcut) + 14;
            const int pill_h = 20;
            const QRect pill(right_edge - pill_w, r.top() + (r.height() - pill_h) / 2, pill_w,
                             pill_h);
            p->setPen(QPen(c.border, 1.0));
            p->setBrush(sel ? c.panel_bg : c.control_bg);
            p->drawRoundedRect(pill, 4.0, 4.0);
            p->setFont(sc_font);
            p->setPen(sel ? c.accent : c.text_secondary);
            p->drawText(pill, Qt::AlignCenter, shortcut);
            right_edge = pill.left() - 10;
        }

        QFont title_font = opt.font;
        if (sel) {
            title_font.setWeight(QFont::Medium);
        }
        p->setFont(title_font);
        p->setPen(c.text_primary);
        p->drawText(QRect(r.left() + 12, r.top(), std::max(10, right_edge - (r.left() + 12)),
                          r.height()),
                    Qt::AlignVCenter | Qt::AlignLeft, title);
        p->restore();
    }

private:
    AppTheme theme_ = AppTheme::Dark;
};

QList<QAction*> flattenMenuActions(const QList<QAction*>& input) {
    QList<QAction*> out;
    for (QAction* act : input) {
        if (act == nullptr) {
            continue;
        }
        if (QMenu* sub = act->menu()) {
            out.append(flattenMenuActions(sub->actions()));
        } else {
            out.push_back(act);
        }
    }
    return out;
}

}  // namespace

CommandPalette::CommandPalette(const QList<QAction*>& actions, AppTheme theme, QWidget* parent)
    : QDialog(parent), actions_(flattenMenuActions(actions)), theme_(theme) {
    setWindowTitle(QStringLiteral("Command Palette"));
    resize(560, 380);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(6);

    input_ = new QLineEdit(this);
    input_->setPlaceholderText(QStringLiteral("Type a command... (Enter to run, Esc to close)"));
    input_->installEventFilter(this);
    root->addWidget(input_);

    list_ = new QListWidget(this);
    list_->setUniformItemSizes(true);
    list_->setItemDelegate(new CommandItemDelegate(theme_, list_));
    root->addWidget(list_, 1);

    connect(input_, &QLineEdit::textChanged, this, [this](const QString&) { rebuildMatches(); });
    connect(input_, &QLineEdit::returnPressed, this, &CommandPalette::executeSelected);
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem*) { executeSelected(); });
    connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem*) { executeSelected(); });

    rebuildMatches();
    input_->setFocus();
}

void CommandPalette::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
        chrome_applied_ = true;
    }
}

bool CommandPalette::eventFilter(QObject* watched, QEvent* event) {
    if (watched == input_ && event->type() == QEvent::KeyPress) {
        const auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Down && list_->count() > 0) {
            list_->setCurrentRow((list_->currentRow() + 1) % list_->count());
            return true;
        }
        if (ke->key() == Qt::Key_Up && list_->count() > 0) {
            list_->setCurrentRow((list_->currentRow() - 1 + list_->count()) % list_->count());
            return true;
        }
        if (ke->key() == Qt::Key_PageDown && list_->count() > 0) {
            list_->setCurrentRow(std::min(list_->count() - 1, list_->currentRow() + 8));
            return true;
        }
        if (ke->key() == Qt::Key_PageUp && list_->count() > 0) {
            list_->setCurrentRow(std::max(0, list_->currentRow() - 8));
            return true;
        }
        if (ke->key() == Qt::Key_Escape) {
            reject();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void CommandPalette::rebuildMatches() {
    const QByteArray q_u8 = input_->text().trimmed().toUtf8();
    const std::string_view needle(q_u8.constData(), static_cast<std::size_t>(q_u8.size()));

    struct Scored {
        QAction* act = nullptr;
        QString label;
        QString shortcut;
        int score = 0;
    };
    std::vector<Scored> matches;

    for (QAction* act : actions_) {
        if (act == nullptr || act->isSeparator() || !act->isEnabled()) {
            continue;
        }
        QString clean = act->text();
        clean.remove(QLatin1Char('&'));
        if (clean.isEmpty()) {
            continue;
        }
        const QByteArray c_u8 = clean.toUtf8();
        const auto sc = engine::fuzzyScore(
            needle, std::string_view(c_u8.constData(), static_cast<std::size_t>(c_u8.size())));
        if (!sc.has_value()) {
            continue;
        }
        const QString sc_str = act->shortcut().toString(QKeySequence::NativeText);
        matches.push_back(Scored{act, clean, sc_str, *sc});
    }

    std::stable_sort(matches.begin(), matches.end(),
                     [](const Scored& a, const Scored& b) { return a.score > b.score; });

    list_->clear();
    filtered_.clear();
    for (const auto& m : matches) {
        filtered_.push_back(m.act);
        auto* item = new QListWidgetItem(m.label, list_);
        item->setData(kShortcutRole, m.shortcut);
    }
    if (list_->count() > 0) {
        list_->setCurrentRow(0);
    }
}

void CommandPalette::executeSelected() {
    const int row = list_->currentRow();
    if (row < 0 || row >= filtered_.size()) {
        return;
    }
    QAction* act = filtered_[row];
    accept();
    if (act != nullptr) {
        act->trigger();
    }
}

}  // namespace avsprism::ui
