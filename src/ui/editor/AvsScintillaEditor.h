#pragma once

#include "engine/AvsLexer.h"
#include "ui/ThemeManager.h"

#include <QPoint>
#include <QString>
#include <QWidget>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

class AvsScintillaEditor final : public QWidget {
    Q_OBJECT

public:
    using KeyInterceptor = std::function<bool(unsigned int vk, bool ctrl, bool shift, bool alt)>;

    explicit AvsScintillaEditor(QWidget* parent = nullptr);
    ~AvsScintillaEditor() override;

    void setText(const QString& text);
    [[nodiscard]] QString text() const;
    [[nodiscard]] std::string utf8Text() const;
    [[nodiscard]] std::size_t cursorByteOffset() const noexcept;
    [[nodiscard]] int currentLine1Based() const noexcept;
    [[nodiscard]] int currentColumn1Based() const noexcept;

    void replaceByteRange(std::size_t start, std::size_t end, const std::string& utf8_replacement,
                          std::size_t caret_offset = std::string::npos);
    void insertTextAtCursor(const QString& text);
    void gotoLineColumn(int line_1based, int column_1based = 1);
    void toggleCommentSelection();

    void setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures);
    void applyTheme(AppTheme theme);

    void setErrorSquiggle(int line_1based, int column_1based, const QString& message);
    void clearErrorSquiggle();

    bool findNext(const QString& query, bool match_case, bool whole_word, bool regex,
                  bool backwards = false);
    bool replaceCurrent(const QString& query, const QString& replacement, bool match_case,
                        bool whole_word, bool regex);
    int replaceAll(const QString& query, const QString& replacement, bool match_case,
                   bool whole_word, bool regex);

    [[nodiscard]] QPoint caretGlobalBottom() const;
    [[nodiscard]] QPoint caretGlobalTop() const;

    void setKeyInterceptor(KeyInterceptor interceptor) { key_interceptor_ = std::move(interceptor); }
    void focusEditor();

signals:
    void textChanged();
    void charAdded(char ch);
    void cursorMoved(std::size_t byte_offset);
    void completionRequested();
    void findRequested(bool show_replace);
    void reloadRequested();
    void saveRequested();
    void focusLost();

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
#ifdef _WIN32
    static LRESULT CALLBACK subclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                         UINT_PTR id, DWORD_PTR ref_data);
    void ensureCreated();
    void applyRestyle();
    void updateLineNumberMarginWidth();
    void updateBraceMatch();
    std::intptr_t send(unsigned int msg, std::uintptr_t wp = 0,
                       std::intptr_t lp = 0) const noexcept;

    HWND sci_hwnd_ = nullptr;
#endif

    engine::AvsLexer lexer_;
    AppTheme theme_ = AppTheme::Dark;
    KeyInterceptor key_interceptor_;
    bool suppress_text_changed_ = false;
    QString pending_initial_text_;
};

}  // namespace avsprism::ui
