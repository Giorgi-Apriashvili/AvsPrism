#include "ui/panels/SettingsDialog.h"
#include "ui/Win11Dwm.h"
#include "ui/panels/ExtensionTemplatesDialog.h"
#include "ui/panels/KeybindingsPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

namespace {

constexpr std::string_view kIconVideo =
    "<rect x='2' y='4' width='20' height='14' rx='2'/><polygon points='10 8 15 11 10 14'/>";
constexpr std::string_view kIconEditor =
    "<polyline points='8 6 2 12 8 18'/><polyline points='16 6 22 12 16 18'/>"
    "<line x1='13' y1='4' x2='11' y2='20'/>";
constexpr std::string_view kIconAuto =
    "<path d='M12 3l1.9 5.1L19 10l-5.1 1.9L12 17l-1.9-5.1L5 10l5.1-1.9z'/>";
constexpr std::string_view kIconSliders =
    "<line x1='4' y1='7' x2='20' y2='7'/><circle cx='9' cy='7' r='2'/>"
    "<line x1='4' y1='17' x2='20' y2='17'/><circle cx='15' cy='17' r='2'/>";
constexpr std::string_view kIconPaths =
    "<path d='M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z'/>";
constexpr std::string_view kIconKeys =
    "<rect x='2' y='6' width='20' height='12' rx='2'/>"
    "<line x1='6' y1='10' x2='6.01' y2='10'/><line x1='10' y1='10' x2='10.01' y2='10'/>"
    "<line x1='14' y1='10' x2='14.01' y2='10'/><line x1='18' y1='10' x2='18.01' y2='10'/>"
    "<line x1='7' y1='14' x2='17' y2='14'/>";
constexpr std::string_view kIconUpdates =
    "<path d='M12 3v12'/><polyline points='7 10 12 15 17 10'/>"
    "<path d='M4 19h16'/>";

QWidget* wrapScrollPage(QWidget* parent, QVBoxLayout*& out_layout) {
    auto* scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* inner = new QWidget(scroll);
    out_layout = new QVBoxLayout(inner);
    out_layout->setContentsMargins(24, 14, 24, 16);
    out_layout->setSpacing(6);
    scroll->setWidget(inner);
    return scroll;
}

void addSection(QVBoxLayout* lay, const QString& title, QWidget* parent) {
    auto* lbl = new QLabel(title.toUpper(), parent);
    lbl->setProperty("role", "section");
    lbl->setContentsMargins(0, lay->count() > 0 ? 10 : 0, 0, 2);
    lay->addWidget(lbl);
}

QFormLayout* addForm(QVBoxLayout* lay) {
    auto* form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(6);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    lay->addLayout(form);
    return form;
}

void addAlignedRow(QFormLayout* form, const QString& label_text, QWidget* field, QWidget* parent) {
    auto* lbl = new QLabel(label_text, parent);
    lbl->setMinimumWidth(198);
    field->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    form->addRow(lbl, field);
}

}  // namespace

SettingsDialog::SettingsDialog(const engine::AppSettings& initial, AppTheme theme,
                               SettingsPage initial_page, QWidget* parent)
    : QDialog(parent), theme_(theme), base_settings_(initial) {
    setWindowTitle(QStringLiteral("AvsPrism Settings"));
    resize(880, 718);
    setMinimumSize(740, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    nav_list_ = new QListWidget(this);
    nav_list_->setObjectName(QStringLiteral("SettingsNav"));
    nav_list_->setFixedWidth(192);
    nav_list_->setFrameShape(QFrame::NoFrame);
    nav_list_->setIconSize(QSize(16, 16));
    nav_list_->setSpacing(2);
    nav_list_->addItem(QStringLiteral("Video & Preview"));
    nav_list_->addItem(QStringLiteral("Editor & Theme"));
    nav_list_->addItem(QStringLiteral("Autocomplete"));
    nav_list_->addItem(QStringLiteral("User Sliders"));
    nav_list_->addItem(QStringLiteral("Paths & Session"));
    nav_list_->addItem(QStringLiteral("Keybindings"));
    nav_list_->addItem(QStringLiteral("Updates & About"));
    refreshNavIcons();
    body->addWidget(nav_list_);

    auto* vsep = new QFrame(this);
    vsep->setObjectName(QStringLiteral("SettingsDivider"));
    vsep->setFixedWidth(1);
    body->addWidget(vsep);

    stack_ = new QStackedWidget(this);
    stack_->addWidget(buildVideoPage());
    stack_->addWidget(buildEditorPage());
    stack_->addWidget(buildAutocompletePage());
    stack_->addWidget(buildSlidersPage());
    stack_->addWidget(buildPathsPage());
    keybindings_page_ = new KeybindingsPage(theme_, this);
    stack_->addWidget(keybindings_page_);
    stack_->addWidget(buildUpdatesPage());
    body->addWidget(stack_, 1);
    root->addLayout(body, 1);

    auto* hsep = new QFrame(this);
    hsep->setObjectName(QStringLiteral("SettingsDivider"));
    hsep->setFixedHeight(1);
    root->addWidget(hsep);

    auto* footer = new QHBoxLayout();
    footer->setContentsMargins(16, 10, 16, 10);
    footer->setSpacing(8);
    auto* defaults_btn = new QPushButton(QStringLiteral("Restore Defaults"), this);
    auto* apply_btn = new QPushButton(QStringLiteral("Apply"), this);
    auto* ok_btn = new QPushButton(QStringLiteral("OK"), this);
    ok_btn->setProperty("accent", true);
    ok_btn->setDefault(true);
    auto* cancel_btn = new QPushButton(QStringLiteral("Cancel"), this);
    footer->addWidget(defaults_btn);
    footer->addStretch(1);
    footer->addWidget(apply_btn);
    footer->addWidget(ok_btn);
    footer->addWidget(cancel_btn);
    root->addLayout(footer);

    connect(nav_list_, &QListWidget::currentRowChanged, this, [this](int idx) {
        stack_->setCurrentIndex(idx);
        refreshNavIcons();
    });
    connect(defaults_btn, &QPushButton::clicked, this, &SettingsDialog::resetToDefaults);
    connect(apply_btn, &QPushButton::clicked, this,
            [this]() { emit settingsApplied(currentSettings()); });
    connect(ok_btn, &QPushButton::clicked, this, [this]() {
        emit settingsApplied(currentSettings());
        accept();
    });
    connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);

    populateFromSettings(initial);
    selectPage(initial_page);
    ensurePolished();
    applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
}

SettingsDialog::~SettingsDialog() {
    cancelUpdateWorker();
}

void SettingsDialog::selectPage(SettingsPage page) {
    const int idx = std::clamp(static_cast<int>(page), 0, stack_->count() - 1);
    nav_list_->setCurrentRow(idx);
    stack_->setCurrentIndex(idx);
    refreshNavIcons();
}

void SettingsDialog::applyTheme(AppTheme theme) {
    theme_ = theme;
    if (keybindings_page_ != nullptr) {
        keybindings_page_->applyTheme(theme_);
    }
    refreshNavIcons();
    applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
}

void SettingsDialog::refreshNavIcons() {
    static constexpr std::string_view kIcons[] = {
        kIconVideo, kIconEditor, kIconAuto, kIconSliders, kIconPaths, kIconKeys, kIconUpdates,
    };
    const auto colors = ThemeManager::colors(theme_);
    const int cur = nav_list_->currentRow();
    for (int i = 0; i < nav_list_->count() && i < 7; ++i) {
        const QColor col = (i == cur) ? colors.accent : colors.text_secondary;
        nav_list_->item(i)->setIcon(ThemeManager::makeSvgIcon(kIcons[i], col, 16));
    }
}

QWidget* SettingsDialog::buildVideoPage() {
    QVBoxLayout* lay = nullptr;
    QWidget* page = wrapScrollPage(this, lay);

    addSection(lay, QStringLiteral("Timeline & Playback"), page);
    vid_drag_update_ =
        new QCheckBox(QStringLiteral("Constantly update video while dragging timeline"), page);
    vid_focus_refresh_ =
        new QCheckBox(QStringLiteral("Focus the video preview upon refresh (F5)"), page);
    vid_refresh_on_click_ = new QCheckBox(
        QStringLiteral("Refresh preview when clicking video after script edits"), page);
    vid_auto_refresh_ =
        new QCheckBox(QStringLiteral("Refresh preview automatically while typing"), page);
    vid_shared_timeline_ = new QCheckBox(QStringLiteral("Shared timeline across tabs"), page);
    vid_shared_same_chars_ = new QCheckBox(
        QStringLiteral("Only on tabs with the same characteristics (frame count && fps)"), page);
    lay->addWidget(vid_drag_update_);
    lay->addWidget(vid_focus_refresh_);
    lay->addWidget(vid_refresh_on_click_);
    lay->addWidget(vid_auto_refresh_);
    lay->addWidget(vid_shared_timeline_);
    auto* sub_row = new QHBoxLayout();
    sub_row->setContentsMargins(22, 0, 0, 0);
    sub_row->addWidget(vid_shared_same_chars_);
    lay->addLayout(sub_row);
    connect(vid_shared_timeline_, &QCheckBox::toggled, vid_shared_same_chars_, &QWidget::setEnabled);

    auto* nav_form = addForm(lay);
    vid_debounce_ms_ = new QSpinBox(page);
    vid_debounce_ms_->setRange(50, 3000);
    vid_debounce_ms_->setSingleStep(50);
    vid_debounce_ms_->setSuffix(QStringLiteral(" ms"));
    addAlignedRow(nav_form, QStringLiteral("Auto-refresh debounce:"), vid_debounce_ms_, page);

    vid_wheel_fn_ = new QComboBox(page);
    vid_wheel_fn_->addItem(QStringLiteral("Zoom viewport"),
                           static_cast<int>(engine::WheelFunction::Zoom));
    vid_wheel_fn_->addItem(QStringLiteral("Frame step"),
                           static_cast<int>(engine::WheelFunction::FrameStep));
    vid_wheel_fn_->addItem(QStringLiteral("Frame step (Ctrl + Wheel zooms)"),
                           static_cast<int>(engine::WheelFunction::FrameStepCtrlZoom));
    addAlignedRow(nav_form, QStringLiteral("Mouse wheel function:"), vid_wheel_fn_, page);

    vid_startup_zoom_ = new QComboBox(page);
    vid_startup_zoom_->addItem(QStringLiteral("Fit to window"),
                               static_cast<int>(engine::StartupZoom::Fit));
    vid_startup_zoom_->addItem(QStringLiteral("100% (1:1 pixels)"),
                               static_cast<int>(engine::StartupZoom::Percent100));
    vid_startup_zoom_->addItem(QStringLiteral("Startup with last zoom settings"),
                               static_cast<int>(engine::StartupZoom::RememberLast));
    addAlignedRow(nav_form, QStringLiteral("Startup zoom:"), vid_startup_zoom_, page);

    addSection(lay, QStringLiteral("Colorimetry & Display Defaults"), page);
    auto* col_form = addForm(lay);
    vid_matrix_ = new QComboBox(page);
    vid_matrix_->addItems({QStringLiteral("Auto (from frame properties / resolution)"),
                           QStringLiteral("BT.709 (HD)"), QStringLiteral("BT.601 (SD)"),
                           QStringLiteral("BT.2020 NCL (UHD)"), QStringLiteral("SMPTE 240M"),
                           QStringLiteral("FCC"), QStringLiteral("YCgCo"),
                           QStringLiteral("Identity")});
    addAlignedRow(col_form, QStringLiteral("Default YUV \u2192 RGB matrix:"), vid_matrix_, page);

    vid_range_ = new QComboBox(page);
    vid_range_->addItems({QStringLiteral("Auto (TV limited for YUV)"),
                          QStringLiteral("Limited (TV 16-235)"), QStringLiteral("Full (PC 0-255)")});
    addAlignedRow(col_form, QStringLiteral("Default color range:"), vid_range_, page);

    vid_hdr_out_ = new QComboBox(page);
    vid_hdr_out_->addItems({QStringLiteral("Auto (SDR for SDR, HDR10 for PQ/HLG)"),
                            QStringLiteral("Force SDR (Rec.709)"),
                            QStringLiteral("Force HDR10 (PQ)")});
    addAlignedRow(col_form, QStringLiteral("Default HDR output:"), vid_hdr_out_, page);

    vid_tonemap_ = new QComboBox(page);
    vid_tonemap_->addItems({QStringLiteral("Off (Clip)"), QStringLiteral("ITU-R BT.2390"),
                            QStringLiteral("Hable (Uncharted 2)"), QStringLiteral("Reinhard")});
    addAlignedRow(col_form, QStringLiteral("Default HDR tone mapping:"), vid_tonemap_, page);

    vid_snapshot_depth_ = new QComboBox(page);
    vid_snapshot_depth_->addItem(
        QStringLiteral("Auto (8-bit for 8-bit, 16-bit for 10-bit+ clips)"),
        static_cast<int>(engine::SnapshotBitDepth::Auto));
    vid_snapshot_depth_->addItem(QStringLiteral("8-bit RGB (24-bit)"),
                                 static_cast<int>(engine::SnapshotBitDepth::Bit8));
    vid_snapshot_depth_->addItem(QStringLiteral("16-bit RGB (48-bit lossless)"),
                                 static_cast<int>(engine::SnapshotBitDepth::Bit16));
    addAlignedRow(col_form, QStringLiteral("Snapshot bit depth (PNG / TIFF):"),
                  vid_snapshot_depth_, page);

    vid_pixel_grid_ =
        new QCheckBox(QStringLiteral("Show pixel grid overlay when zoomed \u2265 800%"), page);
    vid_alpha_checker_ = new QCheckBox(QStringLiteral("Show alpha transparency checkerboard"), page);
    lay->addWidget(vid_pixel_grid_);
    lay->addWidget(vid_alpha_checker_);

    addSection(lay, QStringLiteral("Frame Cache & Prefetch"), page);
    auto* cache_form = addForm(lay);
    vid_cache_mb_ = new QSpinBox(page);
    vid_cache_mb_->setRange(64, 8192);
    vid_cache_mb_->setSingleStep(64);
    vid_cache_mb_->setSuffix(QStringLiteral(" MB"));
    addAlignedRow(cache_form, QStringLiteral("Frame cache budget per tab:"), vid_cache_mb_, page);

    auto* pf_row_w = new QWidget(page);
    auto* pf_row = new QHBoxLayout(pf_row_w);
    pf_row->setContentsMargins(0, 0, 0, 0);
    pf_row->setSpacing(10);
    vid_prefetch_ahead_ = new QSpinBox(pf_row_w);
    vid_prefetch_ahead_->setRange(0, 64);
    vid_prefetch_ahead_->setSuffix(QStringLiteral(" ahead"));
    vid_prefetch_behind_ = new QSpinBox(pf_row_w);
    vid_prefetch_behind_->setRange(0, 16);
    vid_prefetch_behind_->setSuffix(QStringLiteral(" behind"));
    pf_row->addWidget(vid_prefetch_ahead_, 1);
    pf_row->addWidget(vid_prefetch_behind_, 1);
    addAlignedRow(cache_form, QStringLiteral("Prefetch frames:"), pf_row_w, page);

    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::buildEditorPage() {
    QVBoxLayout* lay = nullptr;
    QWidget* page = wrapScrollPage(this, lay);

    addSection(lay, QStringLiteral("Appearance & Layout"), page);
    auto* app_form = addForm(lay);
    ed_theme_ = new QComboBox(page);
    ed_theme_->addItem(QStringLiteral("Prism Obsidian (Dark)"), true);
    ed_theme_->addItem(QStringLiteral("Prism Daylight (Light)"), false);
    addAlignedRow(app_form, QStringLiteral("Application theme:"), ed_theme_, page);

    ed_split_ = new QComboBox(page);
    ed_split_->addItem(QStringLiteral("Editor Above, Video Below (Vertical)"), true);
    ed_split_->addItem(QStringLiteral("Editor Left, Video Right (Horizontal)"), false);
    addAlignedRow(app_form, QStringLiteral("Workspace layout:"), ed_split_, page);

    addSection(lay, QStringLiteral("Code Editor"), page);
    auto* ed_form = addForm(lay);
    ed_font_family_ = new QComboBox(page);
    ed_font_family_->addItem(QStringLiteral("Auto (Cascadia Code / JetBrains Mono)"), QString());
    for (const QString& fam : QFontDatabase::families()) {
        if (QFontDatabase::isFixedPitch(fam)) {
            ed_font_family_->addItem(fam, fam);
        }
    }
    addAlignedRow(ed_form, QStringLiteral("Monospace font:"), ed_font_family_, page);

    ed_font_size_ = new QDoubleSpinBox(page);
    ed_font_size_->setRange(7.0, 28.0);
    ed_font_size_->setSingleStep(0.5);
    ed_font_size_->setDecimals(1);
    ed_font_size_->setSuffix(QStringLiteral(" pt"));
    addAlignedRow(ed_form, QStringLiteral("Font size:"), ed_font_size_, page);

    ed_tab_width_ = new QSpinBox(page);
    ed_tab_width_->setRange(1, 16);
    addAlignedRow(ed_form, QStringLiteral("Tab width:"), ed_tab_width_, page);

    ed_spaces_ = new QCheckBox(QStringLiteral("Indent using spaces instead of tab characters"), page);
    ed_word_wrap_ = new QCheckBox(QStringLiteral("Word wrap long lines"), page);
    ed_line_nums_ = new QCheckBox(QStringLiteral("Show line numbers in gutter"), page);
    ed_caret_line_ = new QCheckBox(QStringLiteral("Highlight current active line"), page);
    ed_whitespace_ = new QCheckBox(QStringLiteral("Show whitespace indicators"), page);
    ed_auto_reload_external_ = new QCheckBox(
        QStringLiteral("Automatically reload and refresh scripts modified outside AvsPrism"), page);
    lay->addWidget(ed_spaces_);
    lay->addWidget(ed_word_wrap_);
    lay->addWidget(ed_line_nums_);
    lay->addWidget(ed_caret_line_);
    lay->addWidget(ed_whitespace_);
    lay->addWidget(ed_auto_reload_external_);

    addSection(lay, QStringLiteral("Drag & Drop Extension Templates"), page);
    auto* tmpl_row = new QHBoxLayout();
    tmpl_row->setSpacing(10);
    ed_ext_templates_summary_ = new QLabel(page);
    ed_ext_templates_summary_->setProperty("role", "muted");
    ed_ext_templates_btn_ = new QPushButton(QStringLiteral("Edit Extension-Based Templates..."), page);
    connect(ed_ext_templates_btn_, &QPushButton::clicked, this, [this]() {
        ExtensionTemplatesDialog dlg(working_templates_, theme_, this);
        if (dlg.exec() == QDialog::Accepted) {
            working_templates_ = dlg.templates();
            base_settings_.extension_templates = working_templates_;
            refreshExtensionTemplatesSummary();
            emit extensionTemplatesSaved(working_templates_);
        }
    });
    tmpl_row->addWidget(ed_ext_templates_summary_, 1);
    tmpl_row->addWidget(ed_ext_templates_btn_);
    lay->addLayout(tmpl_row);

    lay->addStretch(1);
    return page;
}

void SettingsDialog::refreshExtensionTemplatesSummary() {
    if (ed_ext_templates_summary_ == nullptr) {
        return;
    }
    ed_ext_templates_summary_->setText(
        QStringLiteral("%1 file extension templates configured (%2)")
            .arg(working_templates_.entries.size())
            .arg(working_templates_.customized ? QStringLiteral("customized")
                                               : QStringLiteral("defaults")));
}

void SettingsDialog::populateFromSettings(const engine::AppSettings& s) {
    base_settings_ = s;
    vid_drag_update_->setChecked(s.video.update_while_dragging);
    vid_focus_refresh_->setChecked(s.video.focus_preview_on_refresh);
    vid_refresh_on_click_->setChecked(s.video.refresh_on_preview_click);
    vid_auto_refresh_->setChecked(s.video.auto_refresh_on_edit);
    vid_debounce_ms_->setValue(s.video.auto_refresh_debounce_ms);
    vid_shared_timeline_->setChecked(s.video.shared_timeline);
    vid_shared_same_chars_->setChecked(s.video.shared_timeline_same_chars_only);
    vid_shared_same_chars_->setEnabled(s.video.shared_timeline);
    if (const int idx = vid_wheel_fn_->findData(static_cast<int>(s.video.mouse_wheel)); idx >= 0) {
        vid_wheel_fn_->setCurrentIndex(idx);
    }
    if (const int idx = vid_startup_zoom_->findData(static_cast<int>(s.video.startup_zoom));
        idx >= 0) {
        vid_startup_zoom_->setCurrentIndex(idx);
    }
    vid_matrix_->setCurrentIndex(std::clamp(s.video.default_yuv_matrix, 0, vid_matrix_->count() - 1));
    vid_range_->setCurrentIndex(std::clamp(s.video.default_color_range, 0, vid_range_->count() - 1));
    vid_hdr_out_->setCurrentIndex(
        std::clamp(s.video.default_hdr_output, 0, vid_hdr_out_->count() - 1));
    vid_tonemap_->setCurrentIndex(std::clamp(s.video.default_tone_map, 0, vid_tonemap_->count() - 1));
    if (const int idx = vid_snapshot_depth_->findData(static_cast<int>(s.video.snapshot_bit_depth));
        idx >= 0) {
        vid_snapshot_depth_->setCurrentIndex(idx);
    }
    vid_pixel_grid_->setChecked(s.video.show_pixel_grid);
    vid_alpha_checker_->setChecked(s.video.show_alpha_checkerboard);
    vid_cache_mb_->setValue(s.video.frame_cache_mb);
    vid_prefetch_ahead_->setValue(s.video.prefetch_ahead);
    vid_prefetch_behind_->setValue(s.video.prefetch_behind);

    ed_theme_->setCurrentIndex(s.editor.dark_theme ? 0 : 1);
    ed_split_->setCurrentIndex(s.editor.vertical_split ? 0 : 1);
    const int fidx = ed_font_family_->findData(QString::fromUtf8(s.editor.font_family));
    ed_font_family_->setCurrentIndex(fidx >= 0 ? fidx : 0);
    ed_font_size_->setValue(s.editor.font_size_pt);
    ed_tab_width_->setValue(s.editor.tab_width);
    ed_spaces_->setChecked(s.editor.indent_with_spaces);
    ed_word_wrap_->setChecked(s.editor.word_wrap);
    ed_line_nums_->setChecked(s.editor.show_line_numbers);
    ed_caret_line_->setChecked(s.editor.highlight_current_line);
    ed_whitespace_->setChecked(s.editor.show_whitespace);
    ed_auto_reload_external_->setChecked(s.editor.auto_reload_external_changes);
    working_templates_ = s.extension_templates;
    refreshExtensionTemplatesSummary();

    ac_enabled_->setChecked(s.autocomplete.enabled);
    ac_min_chars_->setValue(s.autocomplete.min_prefix_chars);
    ac_calltips_->setChecked(s.autocomplete.show_calltips);
    ac_insert_parens_->setChecked(s.autocomplete.insert_parens);
    ac_accept_tab_->setChecked(s.autocomplete.accept_on_tab);
    ac_accept_enter_->setChecked(s.autocomplete.accept_on_enter);

    sl_drag_update_->setChecked(s.sliders.update_while_dragging);
    sl_debounce_ms_->setValue(s.sliders.compile_debounce_ms);
    sl_auto_open_->setChecked(s.sliders.auto_open_drawer);

    path_avs_dll_->setText(QString::fromStdWString(s.paths.avisynth_dll_path.wstring()));
    if (const int idx = path_isolation_mode_->findData(static_cast<int>(s.paths.plugin_isolation));
        idx >= 0) {
        path_isolation_mode_->setCurrentIndex(idx);
    }
    path_auto_respawn_->setChecked(s.paths.auto_respawn_worker);
    path_filter_db_->setText(QString::fromStdWString(s.paths.filter_db_path.wstring()));
    path_quick_save_->setText(QString::fromStdWString(s.paths.quick_save_dir.wstring()));
    path_autoload_list_->clear();
    for (const auto& d : s.paths.autoload_dirs) {
        path_autoload_list_->addItem(QString::fromStdWString(d.wstring()));
    }
    path_restore_session_->setChecked(s.paths.restore_session_on_startup);
    path_autosave_sec_->setValue(s.paths.autosave_interval_sec);
    if (keybindings_page_ != nullptr) {
        keybindings_page_->setKeybindings(s.keybindings);
    }
    upd_auto_check_->setChecked(s.updates.auto_check_on_startup);
}

engine::AppSettings SettingsDialog::currentSettings() const {
    engine::AppSettings s = base_settings_;
    s.video.update_while_dragging = vid_drag_update_->isChecked();
    s.video.focus_preview_on_refresh = vid_focus_refresh_->isChecked();
    s.video.refresh_on_preview_click = vid_refresh_on_click_->isChecked();
    s.video.auto_refresh_on_edit = vid_auto_refresh_->isChecked();
    s.video.auto_refresh_debounce_ms = vid_debounce_ms_->value();
    s.video.shared_timeline = vid_shared_timeline_->isChecked();
    s.video.shared_timeline_same_chars_only = vid_shared_same_chars_->isChecked();
    s.video.mouse_wheel = static_cast<engine::WheelFunction>(vid_wheel_fn_->currentData().toInt());
    s.video.startup_zoom = static_cast<engine::StartupZoom>(vid_startup_zoom_->currentData().toInt());
    s.video.default_yuv_matrix = vid_matrix_->currentIndex();
    s.video.default_color_range = vid_range_->currentIndex();
    s.video.default_hdr_output = vid_hdr_out_->currentIndex();
    s.video.default_tone_map = vid_tonemap_->currentIndex();
    s.video.snapshot_bit_depth =
        static_cast<engine::SnapshotBitDepth>(vid_snapshot_depth_->currentData().toInt());
    s.video.show_pixel_grid = vid_pixel_grid_->isChecked();
    s.video.show_alpha_checkerboard = vid_alpha_checker_->isChecked();
    s.video.frame_cache_mb = vid_cache_mb_->value();
    s.video.prefetch_ahead = vid_prefetch_ahead_->value();
    s.video.prefetch_behind = vid_prefetch_behind_->value();

    s.editor.dark_theme = ed_theme_->currentData().toBool();
    s.editor.vertical_split = ed_split_->currentData().toBool();
    s.editor.font_family = ed_font_family_->currentData().toString().toStdString();
    s.editor.font_size_pt = ed_font_size_->value();
    s.editor.tab_width = ed_tab_width_->value();
    s.editor.indent_with_spaces = ed_spaces_->isChecked();
    s.editor.word_wrap = ed_word_wrap_->isChecked();
    s.editor.show_line_numbers = ed_line_nums_->isChecked();
    s.editor.highlight_current_line = ed_caret_line_->isChecked();
    s.editor.show_whitespace = ed_whitespace_->isChecked();
    s.editor.auto_reload_external_changes = ed_auto_reload_external_->isChecked();
    s.extension_templates = working_templates_;

    s.autocomplete.enabled = ac_enabled_->isChecked();
    s.autocomplete.min_prefix_chars = ac_min_chars_->value();
    s.autocomplete.show_calltips = ac_calltips_->isChecked();
    s.autocomplete.insert_parens = ac_insert_parens_->isChecked();
    s.autocomplete.accept_on_tab = ac_accept_tab_->isChecked();
    s.autocomplete.accept_on_enter = ac_accept_enter_->isChecked();

    s.sliders.update_while_dragging = sl_drag_update_->isChecked();
    s.sliders.compile_debounce_ms = sl_debounce_ms_->value();
    s.sliders.auto_open_drawer = sl_auto_open_->isChecked();

    s.paths.avisynth_dll_path =
        std::filesystem::path(path_avs_dll_->text().trimmed().toStdWString());
    s.paths.plugin_isolation = static_cast<engine::PluginIsolationMode>(
        path_isolation_mode_->currentData().toInt());
    s.paths.auto_respawn_worker = path_auto_respawn_->isChecked();
    s.paths.filter_db_path =
        std::filesystem::path(path_filter_db_->text().trimmed().toStdWString());
    s.paths.quick_save_dir =
        std::filesystem::path(path_quick_save_->text().trimmed().toStdWString());
    s.paths.autoload_dirs.clear();
    for (int i = 0; i < path_autoload_list_->count(); ++i) {
        const QString d = path_autoload_list_->item(i)->text().trimmed();
        if (!d.isEmpty()) s.paths.autoload_dirs.emplace_back(d.toStdWString());
    }
    s.paths.restore_session_on_startup = path_restore_session_->isChecked();
    s.paths.autosave_interval_sec = path_autosave_sec_->value();
    if (keybindings_page_ != nullptr) {
        s.keybindings = keybindings_page_->keybindings();
    }
    s.updates.auto_check_on_startup = upd_auto_check_->isChecked();
    return s;
}

void SettingsDialog::resetToDefaults() {
    populateFromSettings(engine::AppSettings{});
}

}  // namespace avsprism::ui
