#pragma once

#include "engine/AppSettings.h"
#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "engine/SymbolNavigator.h"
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
class ExternalChangeBar;
class FindReplaceBar;
class HoverTooltipWidget;

class EditorPane final : public QWidget {
    Q_OBJECT

public:
    explicit EditorPane(QWidget* parent = nullptr);

    void setAutocompleteEngine(const engine::AutocompleteEngine* engine) noexcept {
        autocomplete_ = engine;
    }
    void setFunctionDocs(const engine::FunctionDocs* docs);
    void setScriptDirectory(const std::filesystem::path& dir) { script_dir_ = dir; }
    void setCurrentFilePath(const std::filesystem::path& path);
    void setAutoloadDirs(std::vector<std::filesystem::path> dirs) {
        autoload_dirs_ = std::move(dirs);
    }
    void setOpenBufferReader(engine::OpenBufferReader reader) {
        open_buffer_reader_ = std::move(reader);
    }
    [[nodiscard]] engine::NavigationContext buildNavigationContext(
        std::string_view script_utf8) const;
    bool triggerHoverAtOffset(std::size_t byte_offset);

    void setText(const QString& text);
    void setTextPreservingState(const QString& text);
    [[nodiscard]] QString text() const;
    [[nodiscard]] std::string utf8Text() const;

    void setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures);
    void setKeybindings(const engine::KeybindingMap* keybindings) noexcept {
        editor_->setKeybindings(keybindings);
    }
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
    void showExternalChangeBar(const QString& script_title, bool has_unsaved_edits);
    void hideExternalChangeBar();

    [[nodiscard]] AvsScintillaEditor* editor() noexcept { return editor_; }
    [[nodiscard]] ExternalChangeBar* externalChangeBar() noexcept { return external_change_bar_; }
    [[nodiscard]] CompletionPopup* completionPopup() noexcept { return completion_popup_; }
    [[nodiscard]] CalltipWidget* calltipWidget() noexcept { return calltip_widget_; }
    [[nodiscard]] HoverTooltipWidget* hoverTooltip() noexcept { return hover_tooltip_; }

signals:
    void textChanged();
    void cursorPositionChanged(int line_1based, int column_1based);
    void appShortcutRequested(avsprism::ui::EditorAppShortcut shortcut);
    void actionTriggered(avsprism::engine::ActionId action);
    void escapeToPreviewRequested();
    void focusGained();
    void filesDropped(const QStringList& paths, std::size_t byte_offset);
    void gotoDefinitionRequested(std::size_t byte_offset);
    void externalReloadRequested();
    void externalDismissRequested();

private:
    void refreshCompletion(bool explicit_trigger);
    void refreshCalltip();
    bool showHoverAt(std::size_t byte_offset, const QPoint& global_top,
                     const QPoint& global_bottom);
    void onCompletionAccepted(const engine::CompletionItem& item);

    FindReplaceBar* find_bar_ = nullptr;
    ExternalChangeBar* external_change_bar_ = nullptr;
    AvsScintillaEditor* editor_ = nullptr;
    CompletionPopup* completion_popup_ = nullptr;
    CalltipWidget* calltip_widget_ = nullptr;
    HoverTooltipWidget* hover_tooltip_ = nullptr;

    const engine::AutocompleteEngine* autocomplete_ = nullptr;
    const engine::FunctionDocs* docs_ = nullptr;
    engine::AutocompleteSettings ac_settings_;
    std::filesystem::path script_dir_;
    std::filesystem::path current_file_path_;
    std::vector<std::filesystem::path> autoload_dirs_;
    engine::OpenBufferReader open_buffer_reader_;
    std::size_t last_replace_start_ = 0;
    std::size_t last_replace_end_ = 0;
    bool explicit_popup_active_ = false;
};

}  // namespace avsprism::ui
