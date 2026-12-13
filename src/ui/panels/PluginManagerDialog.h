#pragma once

#include "avs/PluginCatalog.h"
#include "engine/FunctionDocs.h"
#include "ui/ThemeManager.h"

#include <QDialog>
#include <QString>

#include <filesystem>
#include <vector>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QTreeWidget;

namespace avsprism::ui {

class PluginManagerDialog final : public QDialog {
    Q_OBJECT

public:
    explicit PluginManagerDialog(AppTheme theme, QWidget* parent = nullptr);

    void setCatalog(std::vector<avs::FunctionSignature> signatures,
                    const engine::FunctionDocs* docs);
    void setStatusNote(const QString& note);

signals:
    void insertFunctionRequested(const QString& function_name);
    void autoloadDirAdded(const std::filesystem::path& dir);
    void filterDbImportRequested(const std::filesystem::path& file_path);
    void rescanRequested();

protected:
    void showEvent(QShowEvent* event) override;

private:
    void rebuildTable();
    void updateSelectionDetails();

    AppTheme theme_ = AppTheme::Dark;
    bool chrome_applied_ = false;
    std::vector<avs::FunctionSignature> signatures_;
    const engine::FunctionDocs* docs_ = nullptr;

    QLineEdit* search_edit_ = nullptr;
    QComboBox* source_filter_ = nullptr;
    QLabel* summary_label_ = nullptr;
    QTreeWidget* table_ = nullptr;
    QPlainTextEdit* detail_view_ = nullptr;
};

}  // namespace avsprism::ui
