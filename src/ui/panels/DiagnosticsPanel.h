#pragma once

#include "avs/AvsError.h"

#include <QString>
#include <QWidget>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QTabWidget;
class QTreeWidget;

namespace avsprism::ui {

class DiagnosticsPanel final : public QWidget {
    Q_OBJECT

public:
    explicit DiagnosticsPanel(QWidget* parent = nullptr);

    void clearDiagnostics();
    void setScriptError(const avs::ScriptError& error);
    void setInfoMessage(const QString& message);
    void setFilterGraphText(const QString& dot_text);

signals:
    void errorActivated(int line_1based, int column_1based);
    void filterGraphRequested(int mode);

private:
    QTabWidget* tabs_ = nullptr;
    QTreeWidget* error_tree_ = nullptr;
    QLabel* detail_label_ = nullptr;
    QComboBox* graph_mode_ = nullptr;
    QLabel* graph_summary_ = nullptr;
    QPlainTextEdit* graph_view_ = nullptr;
};

}  // namespace avsprism::ui
