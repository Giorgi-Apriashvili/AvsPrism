#include "ui/editor/EditorTheme.h"

#ifdef _WIN32
#include <Scintilla.h>
#include <windows.h>
#endif

namespace avsprism::ui {

SyntaxPalette syntaxPaletteForTheme(AppTheme theme) noexcept {
    if (theme == AppTheme::Light) {
        return {
            .background = QColor(255, 255, 255),
            .foreground = QColor(24, 28, 36),
            .gutter_bg = QColor(243, 245, 249),
            .gutter_fg = QColor(120, 130, 148),
            .caret = QColor(0, 103, 192),
            .caret_line = QColor(238, 244, 252),
            .selection_bg = QColor(198, 224, 250),
            .brace_bg = QColor(210, 232, 255),
            .brace_fg = QColor(0, 60, 130),
            .comment = QColor(106, 115, 125),
            .number = QColor(0, 92, 197),
            .string_lit = QColor(163, 21, 21),
            .keyword = QColor(175, 0, 120),
            .internal_filter = QColor(0, 103, 192),
            .plugin_filter = QColor(154, 103, 0),
            .script_function = QColor(111, 66, 193),
            .op = QColor(88, 96, 105),
            .slider_tag = QColor(22, 128, 61),
            .identifier = QColor(36, 41, 46),
            .error = QColor(220, 38, 38),
            .popup_bg = QColor(250, 251, 253),
            .popup_border = QColor(203, 213, 225),
            .popup_selected_bg = QColor(219, 234, 254),
            .popup_muted_fg = QColor(100, 116, 139),
        };
    }

    return {
        .background = QColor(27, 30, 38),
        .foreground = QColor(236, 240, 248),
        .gutter_bg = QColor(20, 22, 27),
        .gutter_fg = QColor(110, 120, 145),
        .caret = QColor(76, 194, 255),
        .caret_line = QColor(34, 39, 50),
        .selection_bg = QColor(46, 78, 120),
        .brace_bg = QColor(52, 76, 110),
        .brace_fg = QColor(255, 255, 255),
        .comment = QColor(110, 120, 145),
        .number = QColor(103, 232, 249),
        .string_lit = QColor(253, 186, 116),
        .keyword = QColor(244, 114, 182),
        .internal_filter = QColor(76, 194, 255),
        .plugin_filter = QColor(245, 196, 81),
        .script_function = QColor(192, 132, 252),
        .op = QColor(160, 174, 192),
        .slider_tag = QColor(52, 211, 153),
        .identifier = QColor(226, 232, 240),
        .error = QColor(248, 113, 113),
        .popup_bg = QColor(24, 27, 34),
        .popup_border = QColor(56, 64, 82),
        .popup_selected_bg = QColor(42, 68, 108),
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

}  // namespace

void configureScintillaControl(void* sci_hwnd) noexcept {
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
    sciSend(hwnd, SCI_SETCARETWIDTH, 2);
    sciSend(hwnd, SCI_SETEOLMODE, SC_EOL_LF);
    sciSend(hwnd, SCI_SETSCROLLWIDTHTRACKING, 1);
    sciSend(hwnd, SCI_SETSCROLLWIDTH, 1);

    sciSend(hwnd, SCI_SETMARGINTYPEN, kMarginLineNumbers, SC_MARGIN_NUMBER);
    sciSend(hwnd, SCI_SETMARGINTYPEN, kMarginError, SC_MARGIN_SYMBOL);
    sciSend(hwnd, SCI_SETMARGINWIDTHN, kMarginError, 14);
    sciSend(hwnd, SCI_SETMARGINMASKN, kMarginError, 1 << kMarkerError);

    sciSend(hwnd, SCI_SETMARGINTYPEN, kMarginFold, SC_MARGIN_SYMBOL);
    sciSend(hwnd, SCI_SETMARGINMASKN, kMarginFold, SC_MASK_FOLDERS);
    sciSend(hwnd, SCI_SETMARGINWIDTHN, kMarginFold, 14);
    sciSend(hwnd, SCI_SETMARGINSENSITIVEN, kMarginFold, 1);
    sciSend(hwnd, SCI_SETAUTOMATICFOLD,
            SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CLICK | SC_AUTOMATICFOLD_CHANGE);

    sciSend(hwnd, SCI_MARKERDEFINE, kMarkerError, SC_MARK_CIRCLE);
    sciSend(hwnd, SCI_MARKERSETFORE, kMarkerError, RGB(248, 113, 113));
    sciSend(hwnd, SCI_MARKERSETBACK, kMarkerError, RGB(220, 38, 38));

    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPEN, SC_MARK_BOXMINUS);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDER, SC_MARK_BOXPLUS);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERSUB, SC_MARK_VLINE);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERTAIL, SC_MARK_LCORNER);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEREND, SC_MARK_BOXPLUSCONNECTED);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPENMID, SC_MARK_BOXMINUSCONNECTED);
    sciSend(hwnd, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERMIDTAIL, SC_MARK_TCORNER);

    sciSend(hwnd, SCI_INDICSETSTYLE, kIndicatorError, INDIC_SQUIGGLEPIXMAP);
    sciSend(hwnd, SCI_INDICSETFORE, kIndicatorError, RGB(248, 113, 113));
}

void applyScintillaPalette(void* sci_hwnd, AppTheme theme) noexcept {
    auto* hwnd = static_cast<HWND>(sci_hwnd);
    if (hwnd == nullptr) {
        return;
    }
    const SyntaxPalette p = syntaxPaletteForTheme(theme);

    sciSend(hwnd, SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<std::intptr_t>("Cascadia Code"));
    sciSend(hwnd, SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, 1000);
    sciSend(hwnd, SCI_STYLESETBACK, STYLE_DEFAULT, toBgr(p.background));
    sciSend(hwnd, SCI_STYLESETFORE, STYLE_DEFAULT, toBgr(p.foreground));
    sciSend(hwnd, SCI_STYLECLEARALL);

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
