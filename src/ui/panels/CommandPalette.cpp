#include "ui/panels/CommandPalette.h"
#include "engine/AutocompleteEngine.h"
#include "ui/Win11Dwm.h"

#include <QAction>
#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace avsprism::ui {

CommandPalette::CommandPalette(const QList<QAction*>& actions, AppTheme theme, QWidget* parent)
    : QDialog(parent), actions_(actions), theme_(theme) {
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
        const QString display =
            sc_str.isEmpty() ? clean : QStringLiteral("%1    [%2]").arg(clean, sc_str);
        matches.push_back(Scored{act, display, *sc});
    }

    std::stable_sort(matches.begin(), matches.end(),
                     [](const Scored& a, const Scored& b) { return a.score > b.score; });

    list_->clear();
    filtered_.clear();
    for (const auto& m : matches) {
        filtered_.push_back(m.act);
        list_->addItem(m.label);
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
