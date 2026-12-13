#pragma once

#include "ui/ThemeManager.h"

#include <QDialog>
#include <QList>

class QAction;
class QLineEdit;
class QListWidget;

namespace avsprism::ui {

class CommandPalette final : public QDialog {
    Q_OBJECT

public:
    CommandPalette(const QList<QAction*>& actions, AppTheme theme, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rebuildMatches();
    void executeSelected();

    QList<QAction*> actions_;
    QList<QAction*> filtered_;
    AppTheme theme_ = AppTheme::Dark;
    bool chrome_applied_ = false;

    QLineEdit* input_ = nullptr;
    QListWidget* list_ = nullptr;
};

}  // namespace avsprism::ui
