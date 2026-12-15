#pragma once

#include "engine/AppSettings.h"
#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "ui/ThemeManager.h"
#include "ui/editor/AvsScintillaEditor.h"

#include <QString>
#include <QStringList>
#include <QWidget>

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace avsprism::ui {

class CalltipWidget;
class CompletionPopup;
class FindReplaceBar;

class EditorPane final : public QWidget {
    Q_OBJECT

public:
    explicit EditorPane(QWidget* parent = nullptr);

    void setAutocompleteEngine(const engine::AutocompleteEngine* engine) noexcept {
        autocomplete_ = engine;
    }
    void setFunctionDocs(const engine::FunctionDocs* docs);
    void setScriptDirectory(const std::filesystem::path& dir) { script_dir_ = dir; }

    void setText(const QString& text);
    void setTextPreservingState(const QString& text);
    [[nodiscard]] QString text() const;
    [[nodiscard]] std::string utf8Text() const;

    void setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures);
    void applyTheme(AppTheme theme);
    void applySettings(const engine::EditorSettings& editor_settings,
                       const engine::AutocompleteSettings& ac_settings);

    void setErrorSquiggle(int line_1based, int column_1based, const QString& message);
    void clearErrorSquiggle();
    void gotoLineColumn(int line_1based, int column_1based = 1);
    void insertTextAtCursor(const QString& text);
    void openFindBar(bool show_replace);
    void triggerCompletion();
    void toggleComment();
    void focusEditor();
    void hidePopups();

    [[nodiscard]] AvsScintillaEditor* editor() noexcept { return editor_; }
    [[nodiscard]] CompletionPopup* completionPopup() noexcept { return completion_popup_; }
    [[nodiscard]] CalltipWidget* calltipWidget() noexcept { return calltip_widget_; }

signals:
    void textChanged();
    void cursorPositionChanged(int line_1based, int column_1based);
    void appShortcutRequested(avsprism::ui::EditorAppShortcut shortcut);
    void escapeToPreviewRequested();
    void focusGained();
    void filesDropped(const QStringList& paths, std::size_t byte_offset);

private:
    void refreshCompletion(bool explicit_trigger);
    void refreshCalltip();
    void onCompletionAccepted(const engine::CompletionItem& item);

    FindReplaceBar* find_bar_ = nullptr;
    AvsScintillaEditor* editor_ = nullptr;
    CompletionPopup* completion_popup_ = nullptr;
    CalltipWidget* calltip_widget_ = nullptr;

    const engine::AutocompleteEngine* autocomplete_ = nullptr;
    engine::AutocompleteSettings ac_settings_;
    std::filesystem::path script_dir_;
    std::size_t last_replace_start_ = 0;
    std::size_t last_replace_end_ = 0;
    bool explicit_popup_active_ = false;
};

}  // namespace avsprism::ui
