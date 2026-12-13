#include "ui/editor/FindReplaceBar.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace avsprism::ui {

namespace {

constexpr std::string_view kUpSvg = "<polyline points='18 15 12 9 6 15'/>";
constexpr std::string_view kDownSvg = "<polyline points='6 9 12 15 18 9'/>";
constexpr std::string_view kCloseSvg =
    "<line x1='18' y1='6' x2='6' y2='18'/><line x1='6' y1='6' x2='18' y2='18'/>";

}  // namespace

FindReplaceBar::FindReplaceBar(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("FindReplaceBar"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 6, 10, 6);
    root->setSpacing(5);

    auto* find_row = new QHBoxLayout();
    find_row->setSpacing(4);

    find_edit_ = new QLineEdit(this);
    find_edit_->setPlaceholderText(QStringLiteral("Find... (Enter = Next, Shift+Enter = Prev)"));
    find_edit_->setClearButtonEnabled(true);
    find_edit_->installEventFilter(this);
    find_row->addWidget(find_edit_, 1);

    auto makeToggle = [this](const QString& label, const QString& tip) {
        auto* btn = new QToolButton(this);
        btn->setProperty("compact", true);
        btn->setText(label);
        btn->setToolTip(tip);
        btn->setCheckable(true);
        btn->setFixedSize(30, 24);
        return btn;
    };

    case_btn_ = makeToggle(QStringLiteral("Aa"), QStringLiteral("Match Case"));
    word_btn_ = makeToggle(QStringLiteral("ab"), QStringLiteral("Whole Word"));
    regex_btn_ = makeToggle(QStringLiteral(".*"), QStringLiteral("Regular Expression (C++11)"));
    find_row->addWidget(case_btn_);
    find_row->addWidget(word_btn_);
    find_row->addWidget(regex_btn_);

    prev_btn_ = new QToolButton(this);
    prev_btn_->setProperty("iconOnly", true);
    prev_btn_->setFixedSize(26, 24);
    prev_btn_->setToolTip(QStringLiteral("Previous Match (Shift+Enter / Shift+F3)"));

    next_btn_ = new QToolButton(this);
    next_btn_->setProperty("iconOnly", true);
    next_btn_->setFixedSize(26, 24);
    next_btn_->setToolTip(QStringLiteral("Next Match (Enter / F3)"));

    status_label_ = new QLabel(this);
    status_label_->setProperty("role", "muted");
    status_label_->setMinimumWidth(72);

    close_btn_ = new QToolButton(this);
    close_btn_->setProperty("iconOnly", true);
    close_btn_->setFixedSize(24, 24);
    close_btn_->setToolTip(QStringLiteral("Close (Esc)"));

    find_row->addWidget(prev_btn_);
    find_row->addWidget(next_btn_);
    find_row->addWidget(status_label_);
    find_row->addWidget(close_btn_);
    root->addLayout(find_row);

    replace_row_ = new QWidget(this);
    auto* rep_layout = new QHBoxLayout(replace_row_);
    rep_layout->setContentsMargins(0, 0, 0, 0);
    rep_layout->setSpacing(4);

    replace_edit_ = new QLineEdit(replace_row_);
    replace_edit_->setPlaceholderText(QStringLiteral("Replace with..."));
    replace_edit_->installEventFilter(this);
    rep_layout->addWidget(replace_edit_, 1);

    auto* rep_btn = new QPushButton(QStringLiteral("Replace"), replace_row_);
    rep_btn->setProperty("compact", true);
    auto* rep_all_btn = new QPushButton(QStringLiteral("Replace All"), replace_row_);
    rep_all_btn->setProperty("compact", true);
    rep_layout->addWidget(rep_btn);
    rep_layout->addWidget(rep_all_btn);
    root->addWidget(replace_row_);

    connect(prev_btn_, &QToolButton::clicked, this, [this]() { emit findRequested(true); });
    connect(next_btn_, &QToolButton::clicked, this, [this]() { emit findRequested(false); });
    connect(rep_btn, &QPushButton::clicked, this, [this]() { emit replaceRequested(); });
    connect(rep_all_btn, &QPushButton::clicked, this, [this]() { emit replaceAllRequested(); });
    connect(replace_edit_, &QLineEdit::returnPressed, this, [this]() { emit replaceRequested(); });
    connect(close_btn_, &QToolButton::clicked, this, [this]() { closeBar(); });

    applyTheme(AppTheme::Dark);
    hide();
}

void FindReplaceBar::applyTheme(AppTheme theme) {
    const auto c = ThemeManager::colors(theme);
    prev_btn_->setIcon(ThemeManager::makeSvgIcon(kUpSvg, c.text_secondary, 14));
    next_btn_->setIcon(ThemeManager::makeSvgIcon(kDownSvg, c.text_secondary, 14));
    close_btn_->setIcon(ThemeManager::makeSvgIcon(kCloseSvg, c.text_secondary, 14));
}

void FindReplaceBar::open(bool show_replace) {
    replace_row_->setVisible(show_replace);
    status_label_->clear();
    show();
    find_edit_->setFocus();
    find_edit_->selectAll();
}

void FindReplaceBar::closeBar() {
    hide();
    emit closed();
}

void FindReplaceBar::setStatusMessage(const QString& message) {
    status_label_->setText(message);
}

QString FindReplaceBar::query() const { return find_edit_->text(); }
QString FindReplaceBar::replacement() const { return replace_edit_->text(); }
bool FindReplaceBar::matchCase() const { return case_btn_->isChecked(); }
bool FindReplaceBar::wholeWord() const { return word_btn_->isChecked(); }
bool FindReplaceBar::useRegex() const { return regex_btn_->isChecked(); }

bool FindReplaceBar::eventFilter(QObject* watched, QEvent* event) {
    if ((watched == find_edit_ || watched == replace_edit_) && event->type() == QEvent::KeyPress) {
        const auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape) {
            closeBar();
            return true;
        }
        if (ke->key() == Qt::Key_F3) {
            emit findRequested((ke->modifiers() & Qt::ShiftModifier) != 0);
            return true;
        }
        if (watched == find_edit_ &&
            (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)) {
            emit findRequested((ke->modifiers() & Qt::ShiftModifier) != 0);
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void FindReplaceBar::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        closeBar();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

}  // namespace avsprism::ui
