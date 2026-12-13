#include "ui/Win11Dwm.h"

#include <QWidget>

#ifdef _WIN32
#include <dwmapi.h>
#include <windows.h>
#endif

namespace avsprism::ui {

void applyWin11WindowChrome(QWidget* window, bool dark_mode) {
#ifdef _WIN32
    if (window == nullptr) {
        return;
    }
    auto* hwnd = reinterpret_cast<HWND>(window->winId());
    if (hwnd == nullptr) {
        return;
    }

    // DWMWA_USE_IMMERSIVE_DARK_MODE (20 on Win10 2004+ / Win11)
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    const BOOL dark_val = dark_mode ? TRUE : FALSE;
    (void)DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark_val, sizeof(dark_val));

    // DWMWA_WINDOW_CORNER_PREFERENCE (33 on Win11) -> DWMWCP_ROUND (2)
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwcpRound = 2;
    (void)DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &kDwmwcpRound,
                                sizeof(kDwmwcpRound));

    // DWMWA_CAPTION_COLOR (35) & DWMWA_BORDER_COLOR (34) on Win11
    constexpr DWORD kDwmwaBorderColor = 34;
    constexpr DWORD kDwmwaCaptionColor = 35;
    const COLORREF caption_col = dark_mode ? RGB(20, 22, 27) : RGB(243, 245, 249);
    const COLORREF border_col = dark_mode ? RGB(45, 51, 64) : RGB(210, 216, 226);
    (void)DwmSetWindowAttribute(hwnd, kDwmwaCaptionColor, &caption_col, sizeof(caption_col));
    (void)DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &border_col, sizeof(border_col));
#else
    (void)window;
    (void)dark_mode;
#endif
}

}  // namespace avsprism::ui
