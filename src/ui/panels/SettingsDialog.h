#pragma once

#include "engine/AppSettings.h"
#include "engine/Updater.h"
#include "ui/ThemeManager.h"

#include <QDialog>

#include <optional>
#include <stop_token>
#include <thread>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QStackedWidget;

namespace avsprism::ui {

enum class SettingsPage : int {
    Video = 0,
    Editor,
    Autocomplete,
    Sliders,
    Paths,
    Keybindings,
    Updates,
};

class KeybindingsPage;

class SettingsDialog final : public QDialog {
    Q_OBJECT

public:
    SettingsDialog(const engine::AppSettings& initial, AppTheme theme,
                   SettingsPage initial_page = SettingsPage::Video, QWidget* parent = nullptr);
    ~SettingsDialog() override;

    [[nodiscard]] engine::AppSettings currentSettings() const;
    void selectPage(SettingsPage page);
    void applyTheme(AppTheme theme);
    void startUpdateCheck();
    void resetToDefaults();
    void triggerUpdateRestartFlushForTest();
    [[nodiscard]] QPushButton* extensionTemplatesButton() noexcept { return ed_ext_templates_btn_; }
    [[nodiscard]] QLabel* extensionTemplatesSummaryLabel() noexcept {
        return ed_ext_templates_summary_;
    }
    [[nodiscard]] KeybindingsPage* keybindingsPage() noexcept { return keybindings_page_; }

signals:
    void settingsApplied(const avsprism::engine::AppSettings& settings);
    void extensionTemplatesSaved(const avsprism::engine::ExtensionTemplateSet& templates);
    void aboutToLaunchUpdate(const avsprism::engine::AppSettings& settings);
    void restartForUpdateRequested();

private:
    QWidget* buildVideoPage();
    QWidget* buildEditorPage();
    QWidget* buildAutocompletePage();
    QWidget* buildSlidersPage();
    QWidget* buildPathsPage();
    QWidget* buildUpdatesPage();
    void populateFromSettings(const engine::AppSettings& s);
    void refreshExtensionTemplatesSummary();
    void refreshNavIcons();
    void startUpdateDownload();
    void cancelUpdateWorker();

    AppTheme theme_ = AppTheme::Dark;
    engine::AppSettings base_settings_;

    QListWidget* nav_list_ = nullptr;
    QStackedWidget* stack_ = nullptr;

    // Video & Preview
    QCheckBox* vid_drag_update_ = nullptr;
    QCheckBox* vid_focus_refresh_ = nullptr;
    QCheckBox* vid_refresh_on_click_ = nullptr;
    QCheckBox* vid_auto_refresh_ = nullptr;
    QSpinBox* vid_debounce_ms_ = nullptr;
    QCheckBox* vid_shared_timeline_ = nullptr;
    QCheckBox* vid_shared_same_chars_ = nullptr;
    QComboBox* vid_wheel_fn_ = nullptr;
    QComboBox* vid_startup_zoom_ = nullptr;
    QComboBox* vid_matrix_ = nullptr;
    QComboBox* vid_range_ = nullptr;
    QComboBox* vid_hdr_out_ = nullptr;
    QComboBox* vid_tonemap_ = nullptr;
    QComboBox* vid_snapshot_depth_ = nullptr;
    QCheckBox* vid_pixel_grid_ = nullptr;
    QCheckBox* vid_alpha_checker_ = nullptr;
    QSpinBox* vid_cache_mb_ = nullptr;
    QSpinBox* vid_prefetch_ahead_ = nullptr;
    QSpinBox* vid_prefetch_behind_ = nullptr;

    // Editor & Theme
    QComboBox* ed_theme_ = nullptr;
    QComboBox* ed_split_ = nullptr;
    QComboBox* ed_font_family_ = nullptr;
    QDoubleSpinBox* ed_font_size_ = nullptr;
    QSpinBox* ed_tab_width_ = nullptr;
    QCheckBox* ed_spaces_ = nullptr;
    QCheckBox* ed_word_wrap_ = nullptr;
    QCheckBox* ed_line_nums_ = nullptr;
    QCheckBox* ed_caret_line_ = nullptr;
    QCheckBox* ed_whitespace_ = nullptr;
    QCheckBox* ed_auto_reload_external_ = nullptr;
    QLabel* ed_ext_templates_summary_ = nullptr;
    QPushButton* ed_ext_templates_btn_ = nullptr;
    engine::ExtensionTemplateSet working_templates_;

    // Autocomplete
    QCheckBox* ac_enabled_ = nullptr;
    QSpinBox* ac_min_chars_ = nullptr;
    QCheckBox* ac_calltips_ = nullptr;
    QCheckBox* ac_insert_parens_ = nullptr;
    QCheckBox* ac_accept_tab_ = nullptr;
    QCheckBox* ac_accept_enter_ = nullptr;

    // User Sliders
    QCheckBox* sl_drag_update_ = nullptr;
    QSpinBox* sl_debounce_ms_ = nullptr;
    QCheckBox* sl_auto_open_ = nullptr;

    // Paths & Session
    QLineEdit* path_avs_dll_ = nullptr;
    QComboBox* path_isolation_mode_ = nullptr;
    QCheckBox* path_auto_respawn_ = nullptr;
    QListWidget* path_autoload_list_ = nullptr;
    QLineEdit* path_filter_db_ = nullptr;
    QLineEdit* path_quick_save_ = nullptr;
    QCheckBox* path_restore_session_ = nullptr;
    QSpinBox* path_autosave_sec_ = nullptr;

    // Keybindings
    KeybindingsPage* keybindings_page_ = nullptr;

    // Updates & About
    QCheckBox* upd_auto_check_ = nullptr;
    QLabel* upd_status_label_ = nullptr;
    QProgressBar* upd_progress_ = nullptr;
    QPushButton* upd_check_btn_ = nullptr;
    QPushButton* upd_install_btn_ = nullptr;
    QPushButton* upd_notes_btn_ = nullptr;

    engine::InstallMode install_mode_ = engine::InstallMode::Portable;
    std::optional<engine::ReleaseInfo> latest_release_;
    std::stop_source update_stop_;
    std::jthread update_worker_;
};

}  // namespace avsprism::ui
