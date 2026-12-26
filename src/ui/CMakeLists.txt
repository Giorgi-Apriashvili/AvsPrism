add_library(avsprism_ui STATIC
    EmptyStateWidget.h
    EmptyStateWidget.cpp
    KeybindingQt.h
    KeybindingQt.cpp
    MainWindow.h
    MainWindow.cpp
    MainWindowActions.cpp
    MainWindowTools.cpp
    TabManager.h
    TabManager.cpp
    ThemeManager.h
    ThemeManager.cpp
    ToolDrawer.h
    ToolDrawer.cpp
    Win11Dwm.h
    Win11Dwm.cpp
    editor/AvsScintillaEditor.h
    editor/AvsScintillaEditor.cpp
    editor/AvsScintillaEditorSearch.cpp
    editor/CalltipWidget.h
    editor/CalltipWidget.cpp
    editor/CompletionPopup.h
    editor/CompletionPopup.cpp
    editor/EditorPane.h
    editor/EditorPane.cpp
    editor/EditorTheme.h
    editor/EditorTheme.cpp
    editor/ExternalChangeBar.h
    editor/ExternalChangeBar.cpp
    editor/FindReplaceBar.h
    editor/FindReplaceBar.cpp
    editor/HoverTooltipWidget.h
    editor/HoverTooltipWidget.cpp
    editor/ScintillaDropTarget.h
    editor/ScintillaDropTarget.cpp
    panels/AudioTrimDialog.h
    panels/AudioTrimDialog.cpp
    panels/AudioWaveformStrip.h
    panels/AudioWaveformStrip.cpp
    panels/CommandPalette.h
    panels/CommandPalette.cpp
    panels/CropEditorDialog.h
    panels/CropEditorDialog.cpp
    panels/CropTrimPanel.h
    panels/CropTrimPanel.cpp
    panels/DiagnosticsPanel.h
    panels/DiagnosticsPanel.cpp
    panels/ExtensionTemplatesDialog.h
    panels/ExtensionTemplatesDialog.cpp
    panels/InspectorPanel.h
    panels/InspectorPanel.cpp
    panels/KeyCaptureButton.h
    panels/KeyCaptureButton.cpp
    panels/KeybindingsPage.h
    panels/KeybindingsPage.cpp
    panels/MacroPanel.h
    panels/MacroPanel.cpp
    panels/PluginManagerDialog.h
    panels/PluginManagerDialog.cpp
    panels/ResizeCalculatorDialog.h
    panels/ResizeCalculatorDialog.cpp
    panels/ResizeCalculatorConfig.cpp
    panels/ScopePanel.h
    panels/ScopePanel.cpp
    panels/SettingsDialog.h
    panels/SettingsDialog.cpp
    panels/SettingsPages.cpp
    panels/SettingsUpdaterPage.cpp
    panels/SliderPanel.h
    panels/SliderPanel.cpp
    preview/PreviewPane.h
    preview/PreviewPane.cpp
    preview/TimelineWidget.h
    preview/TimelineWidget.cpp
    preview/TransportBar.h
    preview/TransportBar.cpp
    preview/VideoViewport.h
    preview/VideoViewport.cpp
)

add_library(AvsPrism::Ui ALIAS avsprism_ui)

qt_add_resources(avsprism_ui "prism_ui_icons"
    PREFIX "/icons"
    BASE "icons"
    FILES
        icons/avsprism.png
        icons/check_dark.svg
        icons/check_light.svg
        icons/radio_dark.svg
        icons/radio_light.svg
        icons/chevron_down_dark.svg
        icons/chevron_up_dark.svg
        icons/chevron_down_light.svg
        icons/chevron_up_light.svg
)

set_target_properties(avsprism_ui PROPERTIES
    AUTOMOC ON
    AUTORCC ON
)

target_include_directories(avsprism_ui
    PUBLIC
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_ui
    PUBLIC
        AvsPrism::Warnings
        AvsPrism::Avs
        AvsPrism::Engine
        AvsPrism::Render
        AvsPrism::Scripting
        AvsPrism::Scintilla5
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Svg
    PRIVATE
        $<$<PLATFORM_ID:Windows>:dwmapi>
        $<$<PLATFORM_ID:Windows>:ole32>
        $<$<PLATFORM_ID:Windows>:shell32>
)
