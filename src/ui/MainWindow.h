#pragma once

#include "avs/AvsLibrary.h"
#include "engine/AppSettings.h"
#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "engine/ScriptFileWatcher.h"
#include "engine/SessionStore.h"
#include "engine/ThreadPool.h"
#include "engine/WasapiAudioEngine.h"
#include "render/D3D11Device.h"
#include "render/FrameExport.h"
#include "ui/EmptyStateWidget.h"
#include "ui/TabManager.h"
#include "ui/ThemeManager.h"
#include "ui/ToolDrawer.h"
#include "ui/editor/EditorPane.h"
#include "ui/panels/AudioTrimDialog.h"
#include "ui/panels/CropEditorDialog.h"
#include "ui/panels/CropTrimPanel.h"
#include "ui/panels/DiagnosticsPanel.h"
#include "ui/panels/InspectorPanel.h"
#include "ui/panels/MacroPanel.h"
#include "ui/panels/ResizeCalculatorDialog.h"
#include "ui/panels/ScopePanel.h"
#include "ui/panels/SettingsDialog.h"
#include "ui/panels/SliderPanel.h"
#include "ui/preview/PreviewPane.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QProgressBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>

#include <atomic>
#include <chrono>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace avsprism::ui {

struct MainWindowOptions {
    bool enable_session_persistence = true;
    bool quit_app_on_update_restart = true;
    AppTheme initial_theme = AppTheme::Dark;
    bool theme_override = false;
    std::filesystem::path settings_path_override;
    std::filesystem::path session_path_override;
    std::vector<std::filesystem::path> startup_files;
};

enum class FileDropTarget : std::uint8_t {
    Workspace = 0,
    Editor,
};

struct SnapshotSaveChoice {
    std::filesystem::path path;
    render::ImageExportFormat format = render::ImageExportFormat::Png;
    render::ImageBitDepth bit_depth = render::ImageBitDepth::Bit8;
};

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(MainWindowOptions options = {}, QWidget* parent = nullptr);
    ~MainWindow() override;

    void openScriptFile(const std::filesystem::path& path);
    void openInputFile(const std::filesystem::path& path);
    void openInputFiles(const std::vector<std::filesystem::path>& paths);
    void handleDroppedFiles(const QStringList& paths,
                            FileDropTarget target = FileDropTarget::Workspace,
                            std::size_t editor_offset = std::string::npos);
    void openExtensionTemplatesDialog();
    void insertSourceFileDialog();
    void gotoDefinitionAtCursor();
    void gotoDefinitionAt(std::size_t byte_offset);
    void navigateBack();
    [[nodiscard]] std::size_t navigationBackDepth() const noexcept {
        return nav_back_stack_.size();
    }
    void applyTheme(AppTheme theme);
    void applySettings(const engine::AppSettings& settings, bool persist = true);
    void openSettingsDialog(SettingsPage page = SettingsPage::Video,
                            bool auto_check_updates = false);
    [[nodiscard]] const engine::AppSettings& settings() const noexcept { return settings_; }
    [[nodiscard]] bool isClosingForUpdate() const noexcept { return closing_for_update_; }
    [[nodiscard]] bool shutdownForProcessExit(
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000));
    [[nodiscard]] QAction* registeredAction(engine::ActionId id) const noexcept;

    [[nodiscard]] EditorPane* editorPane() noexcept { return editor_; }
    [[nodiscard]] PreviewPane* previewPane() noexcept { return preview_; }
    [[nodiscard]] EmptyStateWidget* emptyStateWidget() noexcept { return empty_state_; }
    [[nodiscard]] bool isEmptyState() const noexcept {
        return tabs_ == nullptr || tabs_->count() == 0;
    }
    [[nodiscard]] ToolDrawer* toolDrawer() noexcept { return drawer_; }
    [[nodiscard]] QSplitter* workspaceSplitter() noexcept { return splitter_; }
    [[nodiscard]] TabManager* tabManager() noexcept { return tabs_; }
    [[nodiscard]] SliderPanel* sliderPanel() noexcept { return slider_panel_; }
    [[nodiscard]] InspectorPanel* inspectorPanel() noexcept { return inspector_; }
    [[nodiscard]] ScopePanel* scopePanel() noexcept { return scope_panel_; }
    [[nodiscard]] CropTrimPanel* cropTrimPanel() noexcept { return crop_trim_; }
    [[nodiscard]] CropEditorDialog* cropEditorDialog() noexcept { return crop_editor_; }
    [[nodiscard]] ResizeCalculatorDialog* resizeCalculatorDialog() noexcept { return resize_calc_; }
    [[nodiscard]] AudioTrimDialog* audioTrimDialog() noexcept { return audio_trim_; }
    [[nodiscard]] DiagnosticsPanel* diagnosticsPanel() noexcept { return diagnostics_; }
    [[nodiscard]] QProgressBar* activityProgressBar() noexcept { return status_progress_; }
    [[nodiscard]] QLabel* activityStatusLabel() noexcept { return status_activity_; }
    [[nodiscard]] const engine::AutocompleteEngine& autocompleteEngine() const noexcept {
        return autocomplete_;
    }
    [[nodiscard]] const engine::FunctionDocs& functionDocs() const noexcept {
        return function_docs_;
    }
    void triggerReload() { reloadActiveTab(); }
    void toggleFocus() { toggleFocusBetweenPanes(); }
    void selectTab(int index);
    void openCropEditor();
    void closeCropEditor();
    void openResizeCalculator();
    void openAudioTrimHelper();
    void closeAudioTrimHelper();
    void beginActivity(const std::string& key, const QString& label, int delay_ms = 0,
                       int progress_pct = -1);
    void endActivity(const std::string& key);
    void flashStatusMessage(const QString& message, int duration_ms = 2500);
    [[nodiscard]] std::unique_ptr<QMenu> buildVideoContextMenu();
    [[nodiscard]] static SnapshotSaveChoice resolveSnapshotSaveChoice(
        const std::filesystem::path& raw_path, const QString& selected_filter,
        bool prefer_16bit);
    [[nodiscard]] std::expected<void, QString> exportActiveFrameSnapshotSync(
        const std::filesystem::path& output_path, render::ImageBitDepth bit_depth,
        render::ImageExportFormat format = render::ImageExportFormat::AutoFromExtension);

signals:
    void catalogUpdated();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildMenus();
    void buildLayout();
    void connectSignals();

    void newTab(const QString& title, const QString& script,
                const std::filesystem::path& path = {});
    void attachTabCloseButton(int index);
    void refreshTabTitle(int index);
    void refreshTabTooltips();
    void onActiveTabChanged(int index);
    void onTabCloseRequested(int index);
    void enterEmptyState();
    void exitEmptyState();
    void cycleTab(int delta);
    void openFileDialog();
    void saveActiveTab(bool save_as);
    void reloadActiveTab();
    void toggleSplitOrientation();
    void toggleFocusBetweenPanes();
    void updateFocusBadge(bool video_focused);
    void handleEditorShortcut(EditorAppShortcut shortcut);
    void registerAction(engine::ActionId id, QAction* action);
    void dispatchAction(engine::ActionId id);
    void applyKeybindingsToUi();
    void gotoFrameDialog();
    void syncEditorAutoloadDirs();
    void updateTabImports(ScriptTab& tab);
    void syncWatchedScriptFiles();
    void onExternalFileChanged(const std::filesystem::path& path, const QString& disk_text);
    void applyExternalReloadToTab(int index, const QString& disk_text);
    void acceptPendingExternalReload();
    void dismissPendingExternalReload();
    [[nodiscard]] int findOpenTabByPath(const std::filesystem::path& path) const;

    void rescanPluginCatalogAsync();
    void checkUpdatesOnStartupAsync();
    void requestFilterGraphAsync(int mode);
    void openPluginManagerDialog();
    void openCommandPalette();
    void saveFrameSnapshotDialog();
    void quickSaveFramePng();
    void copyFrameToClipboard();
    void showVideoContextMenu(const QPoint& global_pos);
    void pinActiveTabAsCompare();
    void clearCompareTab();
    void setCompareMode(render::CompareMode mode);
    void syncCompareLabels();
    void runGpuAutocrop(int mod_align);
    void startAsyncAutocrop(int mod_align, int sample_count);
    void cancelAsyncAutocrop();
    void applyCropFromEditor(const engine::CropMargins& margins, engine::CropInsertMode mode);
    void syncCropEditorContext();
    void syncResizeCalculatorContext();
    void applyResizeFromCalculator(const QString& resize_command, engine::CropInsertMode mode);
    void syncAudioTrimContext();
    void startAudioTrimLoop();
    void stopAudioTrimLoop();
    void refreshAudioTrimWaveformAsync(const engine::AudioLoopWindow& window);
    void applyTrimFromAudioHelper(const QString& trim_command, engine::CropInsertMode mode);
    void syncAudioPlayback(bool playing);
    void saveSessionSnapshot();
    bool restoreSessionSnapshot();
    [[nodiscard]] std::filesystem::path settingsFilePath() const;
    [[nodiscard]] std::filesystem::path sessionFilePath() const;
    void saveSettingsPatch(const std::function<void(engine::AppSettings&)>& patch_fn);
    void reloadSettingsFromDiskPreservingRuntime();
    void flushRuntimeStateBeforeExit();
    void stopRuntimeAndCloseAuxiliaryWindows();
    void updateStatusAvsLabel(std::size_t plugins, std::size_t internals);
    void updateStatusClipInfo();
    void updateTelemetryDisplay();
    void refreshActivityBar();
    void refreshChromeIcons();

    struct ActiveTask {
        QString label;
        QElapsedTimer started;
        int delay_ms = 0;
        int progress_pct = -1;
        std::uint64_t order = 0;
    };

    struct NavLocation {
        int tab_id = 0;
        std::filesystem::path file_path;
        int line = 1;
        int column = 1;
    };

    MainWindowOptions options_;
    engine::AppSettings settings_;
    AppTheme theme_ = AppTheme::Dark;
    bool chrome_applied_ = false;
    bool syncing_editor_ = false;
    bool auto_reload_ = false;
    bool user_requested_reload_ = false;
    bool settings_file_existed_on_startup_ = false;
    bool closing_for_update_ = false;
    std::size_t last_plugin_count_ = 0;
    std::size_t last_internal_count_ = 0;

    std::shared_ptr<avs::AvsLibrary> avs_lib_;
    std::shared_ptr<render::D3D11Device> d3d_device_;
    engine::AutocompleteEngine autocomplete_;
    engine::FunctionDocs function_docs_;
    engine::WasapiAudioEngine audio_engine_;
    engine::ScriptFileWatcher script_watcher_;
    engine::ThreadPool bg_pool_{2};
    TabManager* tabs_ = nullptr;

    QTabBar* tab_bar_ = nullptr;
    QToolButton* btn_new_tab_ = nullptr;
    QToolButton* btn_reload_ = nullptr;
    QToolButton* btn_auto_reload_ = nullptr;
    QToolButton* btn_split_ = nullptr;
    QToolButton* btn_theme_ = nullptr;
    QToolButton* btn_palette_ = nullptr;
    QToolButton* btn_settings_ = nullptr;
    QAction* act_isolate_tab_ = nullptr;
    QAction* act_respawn_worker_ = nullptr;
    QAction* act_crop_editor_ = nullptr;
    QAction* act_resize_calc_ = nullptr;
    QAction* act_audio_trim_ = nullptr;

    CropEditorDialog* crop_editor_ = nullptr;
    ResizeCalculatorDialog* resize_calc_ = nullptr;
    AudioTrimDialog* audio_trim_ = nullptr;
    QTimer* audio_playhead_timer_ = nullptr;
    bool audio_loop_active_ = false;
    std::uint64_t audio_waveform_gen_ = 0;
    std::shared_ptr<std::atomic<bool>> autocrop_cancel_;
    std::uint64_t autocrop_generation_ = 0;

    QStackedWidget* workspace_stack_ = nullptr;
    EmptyStateWidget* empty_state_ = nullptr;
    QSplitter* splitter_ = nullptr;
    EditorPane* editor_ = nullptr;
    PreviewPane* preview_ = nullptr;

    ToolDrawer* drawer_ = nullptr;
    SliderPanel* slider_panel_ = nullptr;
    InspectorPanel* inspector_ = nullptr;
    ScopePanel* scope_panel_ = nullptr;
    CropTrimPanel* crop_trim_ = nullptr;
    DiagnosticsPanel* diagnostics_ = nullptr;
    MacroPanel* macro_panel_ = nullptr;

    int page_sliders_ = 0;
    int page_inspector_ = 1;
    int page_scopes_ = 2;
    int page_crop_trim_ = 3;
    int page_diagnostics_ = 4;
    int page_macros_ = 5;

    QTimer* debounce_timer_ = nullptr;
    QTimer* autosave_timer_ = nullptr;
    QTimer* activity_timer_ = nullptr;
    QTimer* flash_timer_ = nullptr;
    std::unordered_map<std::string, ActiveTask> active_tasks_;
    std::unordered_map<engine::ActionId, QAction*> action_registry_;
    std::uint64_t next_task_order_ = 1;
    QString flash_message_;
    std::vector<NavLocation> nav_back_stack_;
    std::vector<std::filesystem::path> system_autoload_dirs_;

    QLabel* status_avs_ = nullptr;
    QLabel* status_gpu_ = nullptr;
    QLabel* status_clip_ = nullptr;
    QLabel* status_activity_ = nullptr;
    QProgressBar* status_progress_ = nullptr;
    QLabel* status_pixel_ = nullptr;
    QLabel* status_cursor_ = nullptr;
    QToolButton* status_update_btn_ = nullptr;
    QToolButton* status_focus_btn_ = nullptr;
};

}  // namespace avsprism::ui
