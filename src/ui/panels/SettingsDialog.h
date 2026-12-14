#pragma once

#include "engine/AppSettings.h"
#include "ui/ThemeManager.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QStackedWidget;

namespace avsprism::ui {

enum class SettingsPage : int {
    Video = 0,
    Editor,
    Autocomplete,
    Sliders,
    Paths,
};

class SettingsDialog final : public QDialog {
    Q_OBJECT

public:
    SettingsDialog(const engine::AppSettings& initial, AppTheme theme,
                   SettingsPage initial_page = SettingsPage::Video, QWidget* parent = nullptr);
    ~SettingsDialog() override;

    [[nodiscard]] engine::AppSettings currentSettings() const;
    void selectPage(SettingsPage page);

signals:
    void settingsApplied(const avsprism::engine::AppSettings& settings);

private:
    QWidget* buildVideoPage();
    QWidget* buildEditorPage();
    QWidget* buildAutocompletePage();
    QWidget* buildSlidersPage();
    QWidget* buildPathsPage();
    void populateFromSettings(const engine::AppSettings& s);
    void resetToDefaults();

    AppTheme theme_ = AppTheme::Dark;
    engine::AppSettings base_settings_;

    QListWidget* nav_list_ = nullptr;
    QStackedWidget* stack_ = nullptr;

    // Video & Preview
    QCheckBox* vid_drag_update_ = nullptr;
    QCheckBox* vid_focus_refresh_ = nullptr;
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
    QListWidget* path_autoload_list_ = nullptr;
    QLineEdit* path_filter_db_ = nullptr;
    QLineEdit* path_quick_save_ = nullptr;
    QCheckBox* path_restore_session_ = nullptr;
    QSpinBox* path_autosave_sec_ = nullptr;
};

}  // namespace avsprism::ui
