#include "ui/editor/EditorTheme.h"

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <Scintilla.h>
#include <uxtheme.h>
#include <windows.h>
#endif

namespace avsprism::ui {

SyntaxPalette syntaxPaletteForTheme(AppTheme theme) noexcept {
    if (theme == AppTheme::Light) {
        return {
            .background = QColor(255, 255, 255),
            .foreground = QColor(15, 23, 42),
            .gutter_bg = QColor(244, 247, 251),
            .gutter_fg = QColor(130, 142, 162),
            .caret = QColor(2, 132, 199),
            .caret_line = QColor(239, 246, 255),
            .selection_bg = QColor(191, 219, 254),
            .brace_bg = QColor(219, 234, 254),
            .brace_fg = QColor(3, 105, 161),
            .brace_bad_fg = QColor(220, 38, 38),
            .indent_guide = QColor(226, 232, 240),
            .comment = QColor(100, 116, 139),
            .number = QColor(3, 105, 161),
            .string_lit = QColor(180, 83, 9),
            .keyword = QColor(190, 24, 93),
            .internal_filter = QColor(2, 132, 199),
            .plugin_filter = QColor(161, 98, 7),
            .script_function = QColor(124, 58, 237),
            .op = QColor(71, 85, 105),
            .slider_tag = QColor(21, 128, 61),
            .identifier = QColor(30, 41, 59),
            .error = QColor(220, 38, 38),
            .popup_bg = QColor(255, 255, 255),
            .popup_border = QColor(203, 213, 225),
            .popup_selected_bg = QColor(224, 242, 254),
            .popup_muted_fg = QColor(100, 116, 139),
        };
    }

    return {
        .background = QColor(23, 27, 36),
        .foreground = QColor(237, 241, 247),
        .gutter_bg = QColor(19, 22, 30),
        .gutter_fg = QColor(98, 110, 134),
        .caret = QColor(56, 189, 248),
        .caret_line = QColor(30, 36, 48),
        .selection_bg = QColor(41, 74, 118),
        .brace_bg = QColor(48, 74, 112),
        .brace_fg = QColor(255, 255, 255),
        .brace_bad_fg = QColor(248, 113, 113),
        .indent_guide = QColor(42, 50, 68),
        .comment = QColor(112, 126, 154),
        .number = QColor(103, 232, 249),
        .string_lit = QColor(253, 186, 116),
        .keyword = QColor(244, 114, 182),
        .internal_filter = QColor(56, 189, 248),
        .plugin_filter = QColor(251, 191, 36),
        .script_function = QColor(192, 132, 252),
        .op = QColor(148, 163, 184),
        .slider_tag = QColor(52, 211, 153),
        .identifier = QColor(226, 232, 240),
        .error = QColor(248, 113, 113),
        .popup_bg = QColor(20, 24, 33),
        .popup_border = QColor(50, 60, 80),
        .popup_selected_bg = QColor(38, 63, 102),
        .popup_muted_fg = QColor(148, 163, 184),
    };
}

#ifdef _WIN32
namespace {

COLORREF toBgr(const QColor& c) noexcept {
    return RGB(c.red(), c.green(), c.blue());
}

void sciSend(HWND hwnd, unsigned int msg, std::uintptr_t wp = 0, std::intptr_t lp = 0) noexcept {
    SendMessageW(hwnd, msg, wp, lp);
}

int scaledPx(int logical, double dpr) noexcept {
    return std::max(1, static_cast<int>(std::lround(logical * std::max(1.0, dpr))));
}

}  // namespace

void configureScintillaControl(void* sci_hwnd, double dpr) noexcept {
    auto* hwnd = static_cast<HWND>(sci_hwnd);
    if (hwnd == nullptr) {
        return;
    }
    sciSend(hwnd, SCI_SETTECHNOLOGY, SC_TECHNOLOGY_DIRECTWRITE);
    sciSend(hwnd, SCI_SETBUFFEREDDRAW, 0);
    sciSend(hwnd, SCI_SETCODEPAGE, SC_CP_UTF8);
    sciSend(hwnd, SCI_SETFONTQUALITY, SC_EFF_QUALITY_LCD_OPTIMIZED);
    sciSend(hwnd, SCI_SETILEXER, 0, 0);

    sciSend(hwnd, SCI_SETMULTIPLESELECTION, 1);
    sciSend(hwnd, SCI_SETADDITIONALSELECTIONTYPING, 1);
    sciSend(hwnd, SCI_SETMULTIPASTE, SC_MULTIPASTE_EACH);
    sciSend(hwnd, SCI_SETTABWIDTH, 4);
    sciSend(hwnd, SCI_SETUSETABS, 0);
    sciSend(hwnd, SCI_SETINDENTATIONGUIDES, SC_IV_LOOKBOTH);
    sciSend(hwnd, SCI_SETCARETLINEVISIBLE, 1);
    sciSend(hwnd, SCI_SETCARETLINEVISIBLEALWAYS, 1);
    sciSend(hwnd, SCI_SETCARETWIDTH, scaledPx(2, dpr));
    sciSend(hwnd, SCI_SETEXTRAASCENT, scaledPx(3, dpr));
    sciSend(hwnd, SCI_SETEXTRADESCENT, scaledPx(3, dpr));
    sciSend(hwnd, SCI_SETMARGINLEFT, 0, scaledPx(10, dpr));
    sciSend(hwnd, SCI_SETEOLMODE, SC_EOL_LF);
    sciSend(hwnd, SCI_SETSCROLLWIDTHTRACKING, 1);
    sciSend(hwnd, SCI_SETSCROLLWIDTH, 1);
    sciSend(hwnd, SCI_SETMOUSEDWELLTIME, 400);

    sciSend(hwnd, SCI_SETMARGINTYPEN, kMarginLineNumbers, SC_MARGIN_NUMBER);
    sciSend(hwnd, SCI_SETMARGINTYPEN, kMarginError, SC_MARGIN_SYMBOL);
    sciSend(hwnd, SCI_SETMARGINWIDTHN, kMarginError, scaledPx(14, dpr));
    sciSend(hwnd, SCI_SETMARGINMASKN, kMarginError, 1 << kMarkerError);

    sciSend(hwnd, SCI_SETMARGINTYPEN, kMarginFold, SC_MARGIN_SYMBOL);
    sciSend(hwnd, SCI_SETMARGINMASKN, kMarginFold, SC_MASK_FOLDERS);
    sciSend(hwnd, SCI_SETMARGINWIDTHN, kMarginFold, scaledPx(14, dpr));
    sciSend(hwnd, SCI_SETMARGINSENSITIVEN, kMarginFold, 1);
    sciSend(hwnd, SCI_SETAUTOMATICFOLD,
            SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CLICK | SC_AUTOMATICFOLD_CHANGE);

    sciSend(hwnd, SCI_MARKERDEFINE, kMarkerError, SC_MARK_CIRCLE);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPEN, SC_MARK_BOXMINUS);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDER, SC_MARK_BOXPLUS);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERSUB, SC_MARK_VLINE);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERTAIL, SC_MARK_LCORNER);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEREND, SC_MARK_BOXPLUSCONNECTED);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPENMID, SC_MARK_BOXMINUSCONNECTED);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERMIDTAIL, SC_MARK_TCORNER);

    sciSend(hwnd, SCI_INDICSETSTYLE, kIndicatorError, INDIC_SQUIGGLEPIXMAP);
    sciSend(hwnd, SCI_INDICSETSTYLE, kIndicatorLink, INDIC_PLAIN);
}

void applyScintillaPalette(void* sci_hwnd, AppTheme theme, double dpr,
                           const engine::EditorSettings* settings) noexcept {
    auto* hwnd = static_cast<HWND>(sci_hwnd);
    if (hwnd == nullptr) {
        return;
    }
    const SyntaxPalette p = syntaxPaletteForTheme(theme);

    // Enable native Windows 11 Dark / Light scrollbars on the Win32 Scintilla HWND
    SetWindowTheme(hwnd, theme == AppTheme::Dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);

    const QString family =
        (settings != nullptr && !settings->font_family.empty())
            ? QString::fromUtf8(settings->font_family)
            : ThemeManager::preferredMonoFontFamily();
    const double pt = (settings != nullptr) ? std::clamp(settings->font_size_pt, 7.0, 28.0) : 10.5;
    const QByteArray mono_utf8 = family.toUtf8();
    sciSend(hwnd, SCI_STYLESETFONT, STYLE_DEFAULT,
            reinterpret_cast<std::intptr_t>(mono_utf8.constData()));
    sciSend(hwnd, SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT,
            static_cast<std::intptr_t>(std::lround(pt * 100.0)));
    sciSend(hwnd, SCI_STYLESETBACK, STYLE_DEFAULT, toBgr(p.background));
    sciSend(hwnd, SCI_STYLESETFORE, STYLE_DEFAULT, toBgr(p.foreground));
    sciSend(hwnd, SCI_STYLECLEARALL);

    if (settings != nullptr) {
        sciSend(hwnd, SCI_SETTABWIDTH, static_cast<std::uintptr_t>(std::clamp(settings->tab_width, 1, 16)));
        sciSend(hwnd, SCI_SETUSETABS, settings->indent_with_spaces ? 0 : 1);
        sciSend(hwnd, SCI_SETWRAPMODE, settings->word_wrap ? SC_WRAP_WORD : SC_WRAP_NONE);
        sciSend(hwnd, SCI_SETCARETLINEVISIBLE, settings->highlight_current_line ? 1 : 0);
        sciSend(hwnd, SCI_SETVIEWWS, settings->show_whitespace ? SCWS_VISIBLEALWAYS : SCWS_INVISIBLE);
    }

    sciSend(hwnd, SCI_STYLESETBACK, STYLE_LINENUMBER, toBgr(p.gutter_bg));
    sciSend(hwnd, SCI_STYLESETFORE, STYLE_LINENUMBER, toBgr(p.gutter_fg));
    sciSend(hwnd, SCI_SETFOLDMARGINCOLOUR, 1, toBgr(p.gutter_bg));
    sciSend(hwnd, SCI_SETFOLDMARGINHICOLOUR, 1, toBgr(p.gutter_bg));
    sciSend(hwnd, SCI_SETCARETFORE, toBgr(p.caret));
    sciSend(hwnd, SCI_SETCARETLINEBACK, toBgr(p.caret_line));
    sciSend(hwnd, SCI_SETSELBACK, 1, toBgr(p.selection_bg));
    sciSend(hwnd, SCI_STYLESETBACK, STYLE_BRACELIGHT, toBgr(p.brace_bg));
    sciSend(hwnd, SCI_STYLESETFORE, STYLE_BRACELIGHT, toBgr(p.brace_fg));
    sciSend(hwnd, SCI_STYLESETBOLD, STYLE_BRACELIGHT, 1);
    sciSend(hwnd, SCI_STYLESETFORE, STYLE_BRACEBAD, toBgr(p.brace_bad_fg));
    sciSend(hwnd, SCI_STYLESETBOLD, STYLE_BRACEBAD, 1);
    sciSend(hwnd, SCI_STYLESETFORE, STYLE_INDENTGUIDE, toBgr(p.indent_guide));
    sciSend(hwnd, SCI_STYLESETBACK, STYLE_INDENTGUIDE, toBgr(p.background));

    sciSend(hwnd, SCI_MARKERSETFORE, kMarkerError, toBgr(p.error));
    sciSend(hwnd, SCI_MARKERSETBACK, kMarkerError, toBgr(p.error));
    sciSend(hwnd, SCI_INDICSETFORE, kIndicatorError, toBgr(p.error));
    sciSend(hwnd, SCI_INDICSETFORE, kIndicatorLink, toBgr(p.caret));

    sciSend(hwnd, SCI_SETMARGINWIDTHN, kMarginError, scaledPx(14, dpr));
    sciSend(hwnd, SCI_SETMARGINWIDTHN, kMarginFold, scaledPx(14, dpr));

    const auto set_st = [hwnd](engine::AvsStyleId id, const QColor& col, bool bold = false,
                               bool italic = false) {
        const auto idx = static_cast<std::uintptr_t>(id);
        sciSend(hwnd, SCI_STYLESETFORE, idx, toBgr(col));
        sciSend(hwnd, SCI_STYLESETBOLD, idx, bold ? 1 : 0);
        sciSend(hwnd, SCI_STYLESETITALIC, idx, italic ? 1 : 0);
    };

    set_st(engine::AvsStyleId::Comment, p.comment, false, true);
    set_st(engine::AvsStyleId::Number, p.number);
    set_st(engine::AvsStyleId::String, p.string_lit);
    set_st(engine::AvsStyleId::Keyword, p.keyword, true);
    set_st(engine::AvsStyleId::InternalFilter, p.internal_filter);
    set_st(engine::AvsStyleId::PluginFilter, p.plugin_filter, true);
    set_st(engine::AvsStyleId::ScriptFunction, p.script_function);
    set_st(engine::AvsStyleId::Operator, p.op);
    set_st(engine::AvsStyleId::SliderTag, p.slider_tag, true);
    set_st(engine::AvsStyleId::Identifier, p.identifier);

    for (int m = SC_MARKNUM_FOLDEREND; m <= SC_MARKNUM_FOLDEROPEN; ++m) {
        sciSend(hwnd, SCI_MARKERSETFORE, static_cast<std::uintptr_t>(m), toBgr(p.gutter_bg));
        sciSend(hwnd, SCI_MARKERSETBACK, static_cast<std::uintptr_t>(m), toBgr(p.gutter_fg));
    }
}
#endif

}  // namespace avsprism::ui
