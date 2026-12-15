#pragma once

#include "engine/AppSettings.h"
#include "engine/AvsLexer.h"
#include "engine/Keybindings.h"
#include "ui/ThemeManager.h"

#include <QPoint>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

enum class EditorAppShortcut : std::uint8_t {
    Reload = 0,
    ToggleFocus,
    Save,
    SaveAs,
    SaveSnapshot,
    CopyFrame,
    NewTab,
    OpenFile,
    CloseTab,
    NextTab,
    PrevTab,
    CommandPalette,
    PlayPause,
    ToggleBookmark,
    NextBookmark,
    PrevBookmark,
    StepPrevFrame,
    StepNextFrame,
    StepPrevSec,
    StepNextSec,
    ZoomFit,
    Zoom100,
    ToggleDrawer,
    GotoFrame,
    OpenSettings,
    CropEditor,
    ResizeCalculator,
    AudioTrimHelper,
    InsertSource,
    GotoDefinition,
    NavigateBack,
};

#ifdef _WIN32
class ScintillaDropTarget;
#endif

class AvsScintillaEditor final : public QWidget {
    Q_OBJECT

public:
    using KeyInterceptor = std::function<bool(unsigned int vk, bool ctrl, bool shift, bool alt)>;

    explicit AvsScintillaEditor(QWidget* parent = nullptr);
    ~AvsScintillaEditor() override;

    [[nodiscard]] QSize sizeHint() const override { return QSize(760, 300); }

    void setText(const QString& text);
    // Updates script contents in-place while preserving Undo history, caret, and scroll offset.
    void setTextPreservingState(const QString& text);

    [[nodiscard]] QString text() const;
    [[nodiscard]] std::string utf8Text() const;
    [[nodiscard]] std::size_t cursorByteOffset() const noexcept;
    [[nodiscard]] std::size_t byteOffsetAtPoint(const QPoint& local_pos) const noexcept;
    [[nodiscard]] int currentLine1Based() const noexcept;
    [[nodiscard]] int currentColumn1Based() const noexcept;

    void replaceByteRange(std::size_t start, std::size_t end, const std::string& utf8_replacement,
                          std::size_t caret_offset = std::string::npos);
    void insertTextAtCursor(const QString& text);
    void gotoLineColumn(int line_1based, int column_1based = 1);
    void toggleCommentSelection();
    void undo();
    void adjustZoom(int delta);
    void resetZoom();
    [[nodiscard]] void* nativeScintillaHwnd() const noexcept;

    void setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures);
    void setKeybindings(const engine::KeybindingMap* keybindings) noexcept {
        keybindings_ = keybindings;
    }
    bool processShortcutKey(unsigned int vk, bool ctrl, bool shift, bool alt);
    void applyTheme(AppTheme theme);
    void applyEditorSettings(const engine::EditorSettings& settings);

    void setErrorSquiggle(int line_1based, int column_1based, const QString& message);
    void clearErrorSquiggle();
    [[nodiscard]] int errorLine1Based() const noexcept { return error_line_1based_; }
    [[nodiscard]] const QString& errorMessage() const noexcept { return error_message_; }
    [[nodiscard]] int lineForByteOffset(std::size_t byte_offset) const noexcept;

    void setLinkIndicator(std::size_t start, std::size_t end);
    void clearLinkIndicator();
    [[nodiscard]] bool hasLinkIndicator() const noexcept { return has_link_indicator_; }

    bool findNext(const QString& query, bool match_case, bool whole_word, bool regex,
                  bool backwards = false);
    bool replaceCurrent(const QString& query, const QString& replacement, bool match_case,
                        bool whole_word, bool regex);
    int replaceAll(const QString& query, const QString& replacement, bool match_case,
                   bool whole_word, bool regex);

    [[nodiscard]] QPoint caretGlobalBottom() const;
    [[nodiscard]] QPoint caretGlobalTop() const;
    [[nodiscard]] QPoint pointGlobalTopForOffset(std::size_t byte_offset) const;
    [[nodiscard]] QPoint pointGlobalBottomForOffset(std::size_t byte_offset) const;
    [[nodiscard]] bool isCaretInViewport() const noexcept;

    void setKeyInterceptor(KeyInterceptor interceptor) { key_interceptor_ = std::move(interceptor); }
    void focusEditor();
    [[nodiscard]] bool hasEditorFocus() const noexcept;

signals:
    void textChanged();
    void documentModified(bool is_deletion);
    void charAdded(char ch);
    void cursorMoved(std::size_t byte_offset);
    void completionRequested();
    void findRequested(bool show_replace);
    void appShortcutRequested(avsprism::ui::EditorAppShortcut shortcut);
    void actionTriggered(avsprism::engine::ActionId action);
    void focusGained();
    void focusLost(void* new_focus_hwnd);
    void filesDropped(const QStringList& paths, std::size_t byte_offset);
    void hoverDwellStarted(std::size_t byte_offset, const QPoint& global_top,
                           const QPoint& global_bottom);
    void hoverDwellEnded();
    void ctrlHoverMoved(std::size_t byte_offset);
    void gotoDefinitionAtOffsetRequested(std::size_t byte_offset);

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
#ifdef _WIN32
    static LRESULT CALLBACK subclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                         UINT_PTR id, DWORD_PTR ref_data);
    bool handleGlobalShortcut(unsigned int vk, bool ctrl, bool shift, bool alt);
    void ensureCreated();
    void applyRestyle();
    void updateLineNumberMarginWidth();
    void updateBraceMatch();
    std::intptr_t send(unsigned int msg, std::uintptr_t wp = 0,
                       std::intptr_t lp = 0) const noexcept;

    HWND sci_hwnd_ = nullptr;
    ScintillaDropTarget* drop_target_ = nullptr;
    bool swallow_next_char_ = false;
#endif

    engine::AvsLexer lexer_;
    engine::EditorSettings editor_settings_;
    const engine::KeybindingMap* keybindings_ = nullptr;
    AppTheme theme_ = AppTheme::Dark;
    KeyInterceptor key_interceptor_;
    bool suppress_text_changed_ = false;
    QString pending_initial_text_;
    int error_line_1based_ = 0;
    QString error_message_;
    bool has_link_indicator_ = false;
    std::size_t link_start_ = 0;
    std::size_t link_end_ = 0;
};

}  // namespace avsprism::ui
