#pragma once

#include "ui/ThemeManager.h"

#include <QFrame>
#include <QString>

class QLabel;
class QLineEdit;
class QToolButton;
class QWidget;

namespace avsprism::ui {

class FindReplaceBar final : public QFrame {
    Q_OBJECT

public:
    explicit FindReplaceBar(QWidget* parent = nullptr);

    void open(bool show_replace);
    void closeBar();
    void setStatusMessage(const QString& message);
    void applyTheme(AppTheme theme);

    [[nodiscard]] QString query() const;
    [[nodiscard]] QString replacement() const;
    [[nodiscard]] bool matchCase() const;
    [[nodiscard]] bool wholeWord() const;
    [[nodiscard]] bool useRegex() const;

signals:
    void findRequested(bool backwards);
    void replaceRequested();
    void replaceAllRequested();
    void closed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    QLineEdit* find_edit_ = nullptr;
    QLineEdit* replace_edit_ = nullptr;
    QWidget* replace_row_ = nullptr;
    QToolButton* case_btn_ = nullptr;
    QToolButton* word_btn_ = nullptr;
    QToolButton* regex_btn_ = nullptr;
    QToolButton* prev_btn_ = nullptr;
    QToolButton* next_btn_ = nullptr;
    QToolButton* close_btn_ = nullptr;
    QLabel* status_label_ = nullptr;
};

}  // namespace avsprism::ui
