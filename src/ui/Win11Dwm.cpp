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
    const COLORREF caption_col = dark_mode ? RGB(15, 17, 23) : RGB(241, 244, 249);
    const COLORREF border_col = dark_mode ? RGB(38, 45, 61) : RGB(208, 216, 229);
    (void)DwmSetWindowAttribute(hwnd, kDwmwaCaptionColor, &caption_col, sizeof(caption_col));
    (void)DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &border_col, sizeof(border_col));
#else
    (void)window;
    (void)dark_mode;
#endif
}

void applyWin11PopupChrome(QWidget* popup, bool dark_mode) {
#ifdef _WIN32
    if (popup == nullptr) {
        return;
    }
    auto* hwnd = reinterpret_cast<HWND>(popup->winId());
    if (hwnd == nullptr) {
        return;
    }
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    const BOOL dark_val = dark_mode ? TRUE : FALSE;
    (void)DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark_val, sizeof(dark_val));

    // DWMWCP_ROUNDSMALL (3) provides crisp native Win11 rounded corners + soft DWM shadow
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwcpRoundSmall = 3;
    (void)DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &kDwmwcpRoundSmall,
                                sizeof(kDwmwcpRoundSmall));

    constexpr DWORD kDwmwaBorderColor = 34;
    const COLORREF border_col = dark_mode ? RGB(51, 65, 85) : RGB(203, 213, 225);
    (void)DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &border_col, sizeof(border_col));
#else
    (void)popup;
    (void)dark_mode;
#endif
}

}  // namespace avsprism::ui
