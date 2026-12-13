#pragma once

#include "avs/AvsLibrary.h"
#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "engine/SessionStore.h"
#include "engine/ThreadPool.h"
#include "engine/WasapiAudioEngine.h"
#include "render/D3D11Device.h"
#include "ui/TabManager.h"
#include "ui/ThemeManager.h"
#include "ui/editor/EditorPane.h"
#include "ui/panels/CropTrimPanel.h"
#include "ui/panels/DiagnosticsPanel.h"
#include "ui/panels/InspectorPanel.h"
#include "ui/panels/MacroPanel.h"
#include "ui/panels/ScopePanel.h"
#include "ui/panels/SliderPanel.h"
#include "ui/preview/PreviewPane.h"

#include <QDockWidget>
#include <QLabel>
#include <QMainWindow>
#include <QTabBar>
#include <QTimer>

#include <filesystem>
#include <memory>

namespace avsprism::ui {

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void openScriptFile(const std::filesystem::path& path);

signals:
    void catalogUpdated();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void buildMenus();
    void buildLayout();
    void connectSignals();

    void newTab(const QString& title, const QString& script,
                const std::filesystem::path& path = {});
    void onActiveTabChanged(int index);
    void onTabCloseRequested(int index);
    void openFileDialog();
    void saveActiveTab(bool save_as);
    void reloadActiveTab();
    void applyTheme(AppTheme theme);
    void rescanPluginCatalogAsync();
    void requestFilterGraphAsync(int mode);
    void openPluginManagerDialog();
    void openCommandPalette();
    void saveFrameSnapshotDialog();
    void copyFrameToClipboard();
    void runGpuAutocrop(int mod_align);
    void syncAudioPlayback(bool playing);
    void saveSessionSnapshot();
    bool restoreSessionSnapshot();
    void updateStatusAvsLabel(std::size_t plugins, std::size_t internals);
    void updateStatusClipInfo();
    void updateTelemetryDisplay();

    AppTheme theme_ = AppTheme::Dark;
    bool chrome_applied_ = false;
    bool syncing_editor_ = false;
    bool auto_reload_ = false;

    std::shared_ptr<avs::AvsLibrary> avs_lib_;
    std::shared_ptr<render::D3D11Device> d3d_device_;
    engine::AutocompleteEngine autocomplete_;
    engine::FunctionDocs function_docs_;
    engine::WasapiAudioEngine audio_engine_;
    engine::ThreadPool bg_pool_{2};
    TabManager* tabs_ = nullptr;

    QTabBar* tab_bar_ = nullptr;
    PreviewPane* preview_ = nullptr;
    QDockWidget* editor_dock_ = nullptr;
    EditorPane* editor_ = nullptr;
    QDockWidget* diagnostics_dock_ = nullptr;
    DiagnosticsPanel* diagnostics_ = nullptr;
    QDockWidget* macro_dock_ = nullptr;
    MacroPanel* macro_panel_ = nullptr;
    QDockWidget* slider_dock_ = nullptr;
    SliderPanel* slider_panel_ = nullptr;
    QDockWidget* inspector_dock_ = nullptr;
    InspectorPanel* inspector_ = nullptr;
    QDockWidget* scope_dock_ = nullptr;
    ScopePanel* scope_panel_ = nullptr;
    QDockWidget* crop_trim_dock_ = nullptr;
    CropTrimPanel* crop_trim_ = nullptr;
    QTimer* debounce_timer_ = nullptr;
    QTimer* autosave_timer_ = nullptr;

    QLabel* status_avs_ = nullptr;
    QLabel* status_gpu_ = nullptr;
    QLabel* status_clip_ = nullptr;
    QLabel* status_cursor_ = nullptr;
    QLabel* status_pixel_ = nullptr;
};

}  // namespace avsprism::ui
