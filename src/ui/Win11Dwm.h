#pragma once

class QWidget;

namespace avsprism::ui {

// Applies Windows 11 DWM visual attributes (Immersive Dark Titlebar, rounded corners,
// border tint, and subtle Mica backdrop when supported by the OS build).
void applyWin11WindowChrome(QWidget* window, bool dark_mode);
void applyWin11PopupChrome(QWidget* popup, bool dark_mode);

}  // namespace avsprism::ui
