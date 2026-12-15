#pragma once

#include "engine/ExtensionTemplates.h"
#include "ui/ThemeManager.h"

#include <QDialog>
#include <QString>

class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

namespace avsprism::ui {

class ExtensionTemplatesDialog final : public QDialog {
    Q_OBJECT

public:
    ExtensionTemplatesDialog(const engine::ExtensionTemplateSet& initial, AppTheme theme,
                             QWidget* parent = nullptr);

    [[nodiscard]] const engine::ExtensionTemplateSet& templates() const noexcept {
        return templates_;
    }

    bool selectExtension(const QString& ext);
    bool addExtension(const QString& ext);
    void deleteSelectedExtension();
    void restoreDefaults();
    void applyTheme(AppTheme theme);

    [[nodiscard]] QListWidget* extensionList() noexcept { return ext_list_; }
    [[nodiscard]] QPlainTextEdit* templateEditor() noexcept { return template_edit_; }
    [[nodiscard]] QLineEdit* newExtensionEdit() noexcept { return new_ext_edit_; }
    [[nodiscard]] QPushButton* addButton() noexcept { return add_btn_; }
    [[nodiscard]] QPushButton* deleteButton() noexcept { return delete_btn_; }
    [[nodiscard]] QPushButton* restoreDefaultsButton() noexcept { return defaults_btn_; }
    [[nodiscard]] QLabel* previewLabel() noexcept { return preview_label_; }
    [[nodiscard]] QLabel* statusLabel() noexcept { return status_label_; }

private:
    void rebuildExtensionList(const QString& select_ext = {});
    void onSelectedExtensionChanged(int row);
    void onTemplateTextEdited();
    void updateLivePreview();
    void setStatusNote(const QString& text, bool is_error = false);

    engine::ExtensionTemplateSet templates_;
    AppTheme theme_ = AppTheme::Dark;
    bool syncing_editor_ = false;
    std::string active_ext_;

    QListWidget* ext_list_ = nullptr;
    QLineEdit* new_ext_edit_ = nullptr;
    QPushButton* add_btn_ = nullptr;
    QPushButton* delete_btn_ = nullptr;
    QLabel* active_ext_badge_ = nullptr;
    QPlainTextEdit* template_edit_ = nullptr;
    QFrame* preview_card_ = nullptr;
    QLabel* preview_title_ = nullptr;
    QLabel* preview_label_ = nullptr;
    QFrame* help_card_ = nullptr;
    QLabel* help_label_ = nullptr;
    QLabel* status_label_ = nullptr;
    QPushButton* defaults_btn_ = nullptr;
};

}  // namespace avsprism::ui
