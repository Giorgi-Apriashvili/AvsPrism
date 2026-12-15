#pragma once

#include "engine/AppSettings.h"
#include "engine/AvsLexer.h"
#include "ui/ThemeManager.h"

#include <QColor>

namespace avsprism::ui {

struct SyntaxPalette {
    QColor background;
    QColor foreground;
    QColor gutter_bg;
    QColor gutter_fg;
    QColor caret;
    QColor caret_line;
    QColor selection_bg;
    QColor brace_bg;
    QColor brace_fg;
    QColor brace_bad_fg;
    QColor indent_guide;

    QColor comment;
    QColor number;
    QColor string_lit;
    QColor keyword;
    QColor internal_filter;
    QColor plugin_filter;
    QColor script_function;
    QColor op;
    QColor slider_tag;
    QColor identifier;
    QColor error;

    QColor popup_bg;
    QColor popup_border;
    QColor popup_selected_bg;
    QColor popup_muted_fg;
};

inline constexpr int kMarginLineNumbers = 0;
inline constexpr int kMarginError = 1;
inline constexpr int kMarginFold = 2;
inline constexpr int kMarkerError = 1;
inline constexpr int kIndicatorError = 8;
inline constexpr int kIndicatorLink = 9;

[[nodiscard]] SyntaxPalette syntaxPaletteForTheme(AppTheme theme) noexcept;

#ifdef _WIN32
void configureScintillaControl(void* sci_hwnd, double dpr = 1.0) noexcept;
void applyScintillaPalette(void* sci_hwnd, AppTheme theme, double dpr = 1.0,
                           const engine::EditorSettings* settings = nullptr) noexcept;
#endif

}  // namespace avsprism::ui
