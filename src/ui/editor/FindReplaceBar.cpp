#include "ui/editor/FindReplaceBar.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace avsprism::ui {

FindReplaceBar::FindReplaceBar(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("FindReplaceBar"));
    setFrameShape(QFrame::StyledPanel);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 5, 8, 5);
    root->setSpacing(4);

    // Row 1: Find
    auto* find_row = new QHBoxLayout();
    find_row->setSpacing(4);

    find_edit_ = new QLineEdit(this);
    find_edit_->setPlaceholderText(QStringLiteral("Find..."));
    find_edit_->setClearButtonEnabled(true);
    find_row->addWidget(find_edit_, 1);

    auto makeToggle = [this](const QString& label, const QString& tip) {
        auto* btn = new QToolButton(this);
        btn->setText(label);
        btn->setToolTip(tip);
        btn->setCheckable(true);
        btn->setFixedHeight(24);
        return btn;
    };

    case_btn_ = makeToggle(QStringLiteral("Aa"), QStringLiteral("Match Case"));
    word_btn_ = makeToggle(QStringLiteral("ab"), QStringLiteral("Whole Word"));
    regex_btn_ = makeToggle(QStringLiteral(".*"), QStringLiteral("Regular Expression (C++11)"));
    find_row->addWidget(case_btn_);
    find_row->addWidget(word_btn_);
    find_row->addWidget(regex_btn_);

    auto* prev_btn = new QPushButton(QStringLiteral("Prev"), this);
    auto* next_btn = new QPushButton(QStringLiteral("Next"), this);
    auto* close_btn = new QToolButton(this);
    close_btn->setText(QStringLiteral("x"));
    close_btn->setToolTip(QStringLiteral("Close (Esc)"));
    find_row->addWidget(prev_btn);
    find_row->addWidget(next_btn);
    find_row->addWidget(close_btn);

    status_label_ = new QLabel(this);
    status_label_->setMinimumWidth(84);
    find_row->addWidget(status_label_);
    root->addLayout(find_row);

    // Row 2: Replace (collapsible)
    replace_row_ = new QWidget(this);
    auto* rep_layout = new QHBoxLayout(replace_row_);
    rep_layout->setContentsMargins(0, 0, 0, 0);
    rep_layout->setSpacing(4);

    replace_edit_ = new QLineEdit(replace_row_);
    replace_edit_->setPlaceholderText(QStringLiteral("Replace with..."));
    rep_layout->addWidget(replace_edit_, 1);

    auto* rep_btn = new QPushButton(QStringLiteral("Replace"), replace_row_);
    auto* rep_all_btn = new QPushButton(QStringLiteral("Replace All"), replace_row_);
    rep_layout->addWidget(rep_btn);
    rep_layout->addWidget(rep_all_btn);
    root->addWidget(replace_row_);

    connect(find_edit_, &QLineEdit::returnPressed, this, [this]() {
        emit findRequested(false);
    });
    connect(prev_btn, &QPushButton::clicked, this, [this]() { emit findRequested(true); });
    connect(next_btn, &QPushButton::clicked, this, [this]() { emit findRequested(false); });
    connect(rep_btn, &QPushButton::clicked, this, [this]() { emit replaceRequested(); });
    connect(rep_all_btn, &QPushButton::clicked, this, [this]() { emit replaceAllRequested(); });
    connect(replace_edit_, &QLineEdit::returnPressed, this, [this]() { emit replaceRequested(); });
    connect(close_btn, &QToolButton::clicked, this, [this]() { closeBar(); });

    hide();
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

QString FindReplaceBar::query() const {
    return find_edit_->text();
}

QString FindReplaceBar::replacement() const {
    return replace_edit_->text();
}

bool FindReplaceBar::matchCase() const {
    return case_btn_->isChecked();
}

bool FindReplaceBar::wholeWord() const {
    return word_btn_->isChecked();
}

bool FindReplaceBar::useRegex() const {
    return regex_btn_->isChecked();
}

void FindReplaceBar::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        closeBar();
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
        (event->modifiers() & Qt::ShiftModifier) != 0) {
        emit findRequested(true);
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

}  // namespace avsprism::ui
