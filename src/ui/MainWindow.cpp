#include "ui/MainWindow.h"
#include "avs/AvsEnvironment.h"
#include "avs/PluginCatalog.h"
#include "ui/Win11Dwm.h"
#include "version.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace avsprism::ui {

namespace {

constexpr const char* kDefaultDemoScript = R"(# AvsPrism — AviSynth+ Studio Script (F5 Reload • F6 Switch Focus • Ctrl+Space Autocomplete)
[<separator="Color Grading">]
ColorBarsHD(width=1280, height=720)
ConvertToYUV420(matrix="Rec709")
Tweak(hue=[<"Hue", -180.0, 180.0, 0.0 % 1.0>], sat=[<"Saturation", 0.0, 3.0, 1.00 % 0.05>])
ConvertBits(10)
propSet("_Matrix", 1)
propSet("_ColorRange", 1)
Prefetch(4)
)";

constexpr std::string_view kPlusSvg =
    "<line x1='12' y1='5' x2='12' y2='19'/><line x1='5' y1='12' x2='19' y2='12'/>";
constexpr std::string_view kCloseSvg =
    "<line x1='18' y1='6' x2='6' y2='18'/><line x1='6' y1='6' x2='18' y2='18'/>";
constexpr std::string_view kReloadSvg =
    "<path d='M21 12a9 9 0 1 1-2.64-6.36'/><polyline points='21 3 21 9 15 9'/>";
constexpr std::string_view kSplitVertSvg =
    "<rect x='3' y='3' width='18' height='18' rx='2'/><line x1='3' y1='12' x2='21' y2='12'/>";
constexpr std::string_view kSplitHorzSvg =
    "<rect x='3' y='3' width='18' height='18' rx='2'/><line x1='12' y1='3' x2='12' y2='21'/>";
constexpr std::string_view kMoonSvg =
    "<path d='M21 12.79A9 9 0 1 1 11.21 3 7 7 0 0 0 21 12.79z'/>";
constexpr std::string_view kSunSvg =
    "<circle cx='12' cy='12' r='4'/><line x1='12' y1='2' x2='12' y2='5'/>"
    "<line x1='12' y1='19' x2='12' y2='22'/><line x1='4.93' y1='4.93' x2='7.05' y2='7.05'/>"
    "<line x1='16.95' y1='16.95' x2='19.07' y2='19.07'/><line x1='2' y1='12' x2='5' y2='12'/>"
    "<line x1='19' y1='12' x2='22' y2='12'/>";
constexpr std::string_view kCmdSvg =
    "<polyline points='4 17 10 11 4 5'/><line x1='12' y1='19' x2='20' y2='19'/>";
constexpr std::string_view kGearSvg =
    "<circle cx='12' cy='12' r='3'/><path d='M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06"
    "a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21"
    "a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06"
    "a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3"
    "a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06"
    "a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3"
    "a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06"
    "a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9c.26.6.85 1 1.51 1H21"
    "a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z'/>";
constexpr std::string_view kSlidersSvg =
    "<line x1='4' y1='21' x2='4' y2='14'/><line x1='4' y1='10' x2='4' y2='3'/>"
    "<line x1='12' y1='21' x2='12' y2='12'/><line x1='12' y1='8' x2='12' y2='3'/>"
    "<line x1='20' y1='21' x2='20' y2='16'/><line x1='20' y1='12' x2='20' y2='3'/>"
    "<line x1='1' y1='14' x2='7' y2='14'/><line x1='9' y1='8' x2='15' y2='8'/>"
    "<line x1='17' y1='16' x2='23' y2='16'/>";
constexpr std::string_view kInspectSvg =
    "<circle cx='12' cy='12' r='10'/><line x1='12' y1='16' x2='12' y2='12'/>"
    "<line x1='12' y1='8' x2='12.01' y2='8'/>";
constexpr std::string_view kScopeSvg =
    "<polyline points='22 12 18 12 15 21 9 3 6 12 2 12'/>";
constexpr std::string_view kCropSvg =
    "<path d='M6.13 1L6 16a2 2 0 0 0 2 2h15'/><path d='M1 6.13L16 6a2 2 0 0 1 2 2v15'/>";
constexpr std::string_view kDiagSvg =
    "<circle cx='12' cy='12' r='10'/><line x1='12' y1='8' x2='12' y2='12'/>"
    "<line x1='12' y1='16' x2='12.01' y2='16'/>";
constexpr std::string_view kMacroSvg =
    "<polygon points='13 2 3 14 12 14 11 22 21 10 12 10 13 2'/>";

}  // namespace

MainWindow::MainWindow(MainWindowOptions options, QWidget* parent)
    : QMainWindow(parent), options_(options), theme_(options.initial_theme) {
    setWindowTitle(QStringLiteral("AvsPrism %1").arg(QString::fromUtf8(kVersionString.data())));
    setWindowIcon(ThemeManager::makeAppIcon());
    setAcceptDrops(true);
    resize(1520, 940);

    if (options_.enable_session_persistence) {
        std::error_code ec;
        const auto spath = settingsFilePath();
        settings_file_existed_on_startup_ = std::filesystem::exists(spath, ec) && !ec;
        settings_ = engine::AppSettings::loadOrDefault(spath);
        if (!options_.theme_override) {
            theme_ = settings_.editor.dark_theme ? AppTheme::Dark : AppTheme::Light;
        } else {
            settings_.editor.dark_theme = (theme_ == AppTheme::Dark);
        }
    } else {
        settings_.editor.dark_theme = (theme_ == AppTheme::Dark);
    }

    if (!settings_.paths.avisynth_dll_path.empty()) {
        if (auto lib = avs::AvsLibrary::load(settings_.paths.avisynth_dll_path); lib.has_value()) {
            avs_lib_ = *lib;
        }
    }
    if (!avs_lib_) {
        if (auto lib = avs::AvsLibrary::load(); lib.has_value()) {
            avs_lib_ = *lib;
        }
    }
    if (auto dev = render::D3D11Device::create(/*prefer_warp=*/false); dev.has_value()) {
        d3d_device_ = *dev;
    }

    function_docs_.loadCoreDefaults();
    if (!settings_.paths.filter_db_path.empty()) {
        std::error_code ec;
        if (std::filesystem::exists(settings_.paths.filter_db_path, ec)) {
            (void)function_docs_.importAvsPmodFile(settings_.paths.filter_db_path);
        }
    }
    tabs_ = new TabManager(avs_lib_, this);
    script_watcher_.setCallback([this](engine::FileChangeEvent ev) {
        const QString text = QString::fromUtf8(ev.content_utf8);
        QMetaObject::invokeMethod(
            this,
            [this, path = std::move(ev.path), text]() { onExternalFileChanged(path, text); },
            Qt::QueuedConnection);
    });
    debounce_timer_ = new QTimer(this);
    debounce_timer_->setSingleShot(true);
    debounce_timer_->setInterval(350);
    autosave_timer_ = new QTimer(this);
    autosave_timer_->setInterval(30000);
    activity_timer_ = new QTimer(this);
    activity_timer_->setInterval(120);
    flash_timer_ = new QTimer(this);
    flash_timer_->setSingleShot(true);
    audio_playhead_timer_ = new QTimer(this);
    audio_playhead_timer_->setInterval(30);

    buildLayout();
    buildMenus();
    connectSignals();
    applySettings(settings_, /*persist=*/false);

    if (settings_.video.startup_zoom == engine::StartupZoom::Percent100) {
        preview_->viewport()->setZoomPercent(100.0);
    } else if (settings_.video.startup_zoom == engine::StartupZoom::RememberLast &&
               settings_.video.last_zoom_percent > 5.0) {
        preview_->viewport()->setZoomPercent(settings_.video.last_zoom_percent);
    }

    if (!avs_lib_) {
        preview_->viewport()->showErrorBanner(QStringLiteral(
            "AviSynth.dll not found. Install 64-bit AviSynth+ or set path in Settings."));
    } else {
        rescanPluginCatalogAsync();
    }

    const bool restored = options_.enable_session_persistence &&
                          settings_.paths.restore_session_on_startup && restoreSessionSnapshot();
    if (!options_.startup_files.empty()) {
        openInputFiles(options_.startup_files);
    }
    if (!restored && tabs_->count() == 0 && options_.startup_files.empty()) {
        newTab(QStringLiteral("Demo.avs"), QString::fromUtf8(kDefaultDemoScript));
    } else if (tabs_->count() == 0) {
        enterEmptyState();
    }
    if (options_.enable_session_persistence) {
        autosave_timer_->start();
        if (settings_.updates.auto_check_on_startup) {
            checkUpdatesOnStartupAsync();
        }
    }
    if (auto* app = QApplication::instance()) {
        app->installEventFilter(this);
    }
    applyTheme(theme_);
}

MainWindow::~MainWindow() {
    if (auto* app = QApplication::instance()) {
        app->removeEventFilter(this);
    }
    script_watcher_.stop();
    stopAudioTrimLoop();
    cancelAsyncAutocrop();
    audio_engine_.stop();
    bg_pool_.shutdown();
}

void MainWindow::stopRuntimeAndCloseAuxiliaryWindows() {
    script_watcher_.stop();
    if (debounce_timer_ != nullptr) debounce_timer_->stop();
    if (autosave_timer_ != nullptr) autosave_timer_->stop();
    if (activity_timer_ != nullptr) activity_timer_->stop();
    if (flash_timer_ != nullptr) flash_timer_->stop();
    if (audio_playhead_timer_ != nullptr) audio_playhead_timer_->stop();

    if (preview_ != nullptr && preview_->playback().state() == engine::PlaybackState::Playing) {
        preview_->stopPlayback();
    }
    stopAudioTrimLoop();
    cancelAsyncAutocrop();
    audio_engine_.stop();
    if (macro_panel_ != nullptr) {
        macro_panel_->cancelCliTool();
    }
    if (editor_ != nullptr) {
        editor_->hidePopups();
    }
    closeCropEditor();
    closeAudioTrimHelper();
    if (resize_calc_ != nullptr) {
        resize_calc_->close();
    }
    if (preview_ != nullptr) {
        preview_->viewport()->clearPrimaryFrame();
        preview_->clearCompareFrame();
    }
    if (inspector_ != nullptr) {
        inspector_->setFrame(nullptr);
    }
    if (tabs_ != nullptr) {
        tabs_->beginShutdownAll();
    }
    bg_pool_.requestStop();
}

bool MainWindow::shutdownForProcessExit(std::chrono::milliseconds timeout) {
    stopRuntimeAndCloseAuxiliaryWindows();
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    const bool tabs_ok = (tabs_ == nullptr) || tabs_->shutdownForProcessExit(timeout);
    const auto now = std::chrono::steady_clock::now();
    const auto rem = (now < deadline)
                         ? std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
                         : std::chrono::milliseconds(0);
    const bool pool_ok = bg_pool_.shutdownAndWait(rem);
    return tabs_ok && pool_ok;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!closing_for_update_) {
        flushRuntimeStateBeforeExit();
    }
    stopRuntimeAndCloseAuxiliaryWindows();
    QMainWindow::closeEvent(event);
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (!chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
        chrome_applied_ = true;
    }
}

void MainWindow::buildMenus() {
    auto* file_menu = menuBar()->addMenu(QStringLiteral("&File"));
    auto* act_new = file_menu->addAction(QStringLiteral("&New Script"));
    auto* act_open = file_menu->addAction(QStringLiteral("&Open Script..."));
    auto* act_save = file_menu->addAction(QStringLiteral("&Save"));
    auto* act_save_as = file_menu->addAction(QStringLiteral("Save &As..."));
    auto* act_close = file_menu->addAction(QStringLiteral("&Close Tab"));
    auto* act_next_tab = file_menu->addAction(QStringLiteral("Next Tab"));
    auto* act_prev_tab = file_menu->addAction(QStringLiteral("Previous Tab"));
    auto* switch_tab_menu = file_menu->addMenu(QStringLiteral("Switch to &Tab"));
    for (int i = 0; i < 9; ++i) {
        auto* act_tab = switch_tab_menu->addAction(QStringLiteral("Switch to Tab &%1").arg(i + 1));
        const auto act_id = static_cast<engine::ActionId>(
            static_cast<std::uint16_t>(engine::ActionId::FileTab1) + static_cast<std::uint16_t>(i));
        registerAction(act_id, act_tab);
        connect(act_tab, &QAction::triggered, this, [this, i]() { selectTab(i); });
    }
    file_menu->addSeparator();
    auto* act_snap = file_menu->addAction(QStringLiteral("Save Frame S&napshot..."));
    auto* act_copy_img = file_menu->addAction(QStringLiteral("Copy Frame to &Clipboard"));
    file_menu->addSeparator();
    auto* act_reload = file_menu->addAction(QStringLiteral("&Reload Preview"));
    auto* act_quit = file_menu->addAction(QStringLiteral("E&xit"),
                                          QKeySequence(Qt::ALT | Qt::Key_F4));

    registerAction(engine::ActionId::FileNewTab, act_new);
    registerAction(engine::ActionId::FileOpen, act_open);
    registerAction(engine::ActionId::FileSave, act_save);
    registerAction(engine::ActionId::FileSaveAs, act_save_as);
    registerAction(engine::ActionId::FileCloseTab, act_close);
    registerAction(engine::ActionId::FileNextTab, act_next_tab);
    registerAction(engine::ActionId::FilePrevTab, act_prev_tab);
    registerAction(engine::ActionId::FileSaveSnapshot, act_snap);
    registerAction(engine::ActionId::FileCopyFrame, act_copy_img);
    registerAction(engine::ActionId::FileReload, act_reload);

    connect(act_new, &QAction::triggered, this, [this]() {
        newTab(QStringLiteral("Untitled %1.avs").arg(tabs_->count() + 1),
               QStringLiteral("BlankClip(length=240, width=1280, height=720, pixel_type=\"YV12\")\n"));
    });
    connect(act_open, &QAction::triggered, this, &MainWindow::openFileDialog);
    connect(act_save, &QAction::triggered, this, [this]() { saveActiveTab(false); });
    connect(act_save_as, &QAction::triggered, this, [this]() { saveActiveTab(true); });
    connect(act_close, &QAction::triggered, this,
            [this]() { onTabCloseRequested(tabs_->activeIndex()); });
    connect(act_next_tab, &QAction::triggered, this, [this]() { cycleTab(1); });
    connect(act_prev_tab, &QAction::triggered, this, [this]() { cycleTab(-1); });
    connect(act_snap, &QAction::triggered, this, &MainWindow::saveFrameSnapshotDialog);
    connect(act_copy_img, &QAction::triggered, this, &MainWindow::copyFrameToClipboard);
    connect(act_reload, &QAction::triggered, this, &MainWindow::reloadActiveTab);
    connect(act_quit, &QAction::triggered, this, &QWidget::close);

    auto* edit_menu = menuBar()->addMenu(QStringLiteral("&Edit"));
    auto* act_find = edit_menu->addAction(QStringLiteral("&Find..."));
    auto* act_replace = edit_menu->addAction(QStringLiteral("&Replace..."));
    auto* act_comment = edit_menu->addAction(QStringLiteral("Toggle Line &Comment"));
    auto* act_complete = edit_menu->addAction(QStringLiteral("Trigger &Autocomplete"));
    auto* act_goto_def = edit_menu->addAction(QStringLiteral("Go to &Definition"));
    auto* act_nav_back = edit_menu->addAction(QStringLiteral("Navigate &Back"));
    auto* act_insert_src = edit_menu->addAction(QStringLiteral("Insert &Source..."));
    edit_menu->addSeparator();
    auto* act_zin = edit_menu->addAction(QStringLiteral("Editor Zoom In"));
    auto* act_zout = edit_menu->addAction(QStringLiteral("Editor Zoom Out"));
    auto* act_zreset = edit_menu->addAction(QStringLiteral("Editor Reset Zoom"));
    edit_menu->addSeparator();
    auto* act_keys = edit_menu->addAction(QStringLiteral("&Keyboard Shortcuts..."));
    auto* act_settings = edit_menu->addAction(QStringLiteral("&Settings..."));

    registerAction(engine::ActionId::EditFind, act_find);
    registerAction(engine::ActionId::EditReplace, act_replace);
    registerAction(engine::ActionId::EditToggleComment, act_comment);
    registerAction(engine::ActionId::EditAutocomplete, act_complete);
    registerAction(engine::ActionId::EditGotoDefinition, act_goto_def);
    registerAction(engine::ActionId::EditNavigateBack, act_nav_back);
    registerAction(engine::ActionId::EditInsertSource, act_insert_src);
    registerAction(engine::ActionId::EditZoomIn, act_zin);
    registerAction(engine::ActionId::EditZoomOut, act_zout);
    registerAction(engine::ActionId::EditZoomReset, act_zreset);
    registerAction(engine::ActionId::EditKeybindings, act_keys);
    registerAction(engine::ActionId::EditSettings, act_settings);

    connect(act_find, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) editor_->openFindBar(false);
    });
    connect(act_replace, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) editor_->openFindBar(true);
    });
    connect(act_comment, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) editor_->toggleComment();
    });
    connect(act_complete, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) editor_->triggerCompletion();
    });
    connect(act_goto_def, &QAction::triggered, this, &MainWindow::gotoDefinitionAtCursor);
    connect(act_nav_back, &QAction::triggered, this, &MainWindow::navigateBack);
    connect(act_insert_src, &QAction::triggered, this, &MainWindow::insertSourceFileDialog);
    connect(act_zin, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) editor_->editor()->adjustZoom(1);
    });
    connect(act_zout, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) editor_->editor()->adjustZoom(-1);
    });
    connect(act_zreset, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) editor_->editor()->resetZoom();
    });
    connect(act_keys, &QAction::triggered, this,
            [this]() { openSettingsDialog(SettingsPage::Keybindings); });
    connect(act_settings, &QAction::triggered, this,
            [this]() { openSettingsDialog(SettingsPage::Video); });

    auto* play_menu = menuBar()->addMenu(QStringLiteral("&Video"));
    auto* act_play = play_menu->addAction(QStringLiteral("Play / Pause"));
    auto* act_prev = play_menu->addAction(QStringLiteral("Previous Frame"));
    auto* act_next = play_menu->addAction(QStringLiteral("Next Frame"));
    auto* act_prev_s = play_menu->addAction(QStringLiteral("Back 1 Second"));
    auto* act_next_s = play_menu->addAction(QStringLiteral("Forward 1 Second"));
    auto* act_goto = play_menu->addAction(QStringLiteral("Go to Frame..."));
    play_menu->addSeparator();
    act_crop_editor_ = play_menu->addAction(QStringLiteral("&Crop Editor..."));
    play_menu->addSeparator();
    auto* act_bm_tog = play_menu->addAction(QStringLiteral("Toggle Bookmark"));
    auto* act_bm_next = play_menu->addAction(QStringLiteral("Next Bookmark"));
    auto* act_bm_prev = play_menu->addAction(QStringLiteral("Previous Bookmark"));

    registerAction(engine::ActionId::VideoPlayPause, act_play);
    registerAction(engine::ActionId::VideoPrevFrame, act_prev);
    registerAction(engine::ActionId::VideoNextFrame, act_next);
    registerAction(engine::ActionId::VideoPrevSecond, act_prev_s);
    registerAction(engine::ActionId::VideoNextSecond, act_next_s);
    registerAction(engine::ActionId::VideoGotoFrame, act_goto);
    registerAction(engine::ActionId::ToolsCropEditor, act_crop_editor_);
    registerAction(engine::ActionId::VideoToggleBookmark, act_bm_tog);
    registerAction(engine::ActionId::VideoNextBookmark, act_bm_next);
    registerAction(engine::ActionId::VideoPrevBookmark, act_bm_prev);
    connect(act_play, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) preview_->togglePlayback();
    });
    connect(act_goto, &QAction::triggered, this, &MainWindow::gotoFrameDialog);
    connect(act_crop_editor_, &QAction::triggered, this, &MainWindow::openCropEditor);
    connect(act_bm_tog, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) crop_trim_->toggleBookmarkAtCurrent();
    });
    connect(act_bm_next, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) crop_trim_->jumpNextBookmark();
    });
    connect(act_bm_prev, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) crop_trim_->jumpPrevBookmark();
    });
    connect(act_prev, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) preview_->stepFrames(-1);
    });
    connect(act_next, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) preview_->stepFrames(1);
    });
    connect(act_prev_s, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) {
            preview_->stepFrames(-std::max(1, static_cast<int>(preview_->playback().nominalFps())));
        }
    });
    connect(act_next_s, &QAction::triggered, this, [this]() {
        if (!isEmptyState()) {
            preview_->stepFrames(std::max(1, static_cast<int>(preview_->playback().nominalFps())));
        }
    });

    auto* view_menu = menuBar()->addMenu(QStringLiteral("&View"));
    auto* act_focus = view_menu->addAction(QStringLiteral("Switch Focus: Editor / Video"));
    connect(act_focus, &QAction::triggered, this, &MainWindow::toggleFocusBetweenPanes);
    auto* act_fit = view_menu->addAction(QStringLiteral("Fit to Window"));
    auto* act_100 = view_menu->addAction(QStringLiteral("Zoom 100%"));
    auto* act_grid = view_menu->addAction(QStringLiteral("Pixel Grid (>= 800%)"));
    act_grid->setCheckable(true);
    act_grid->setChecked(true);
    auto* act_alpha = view_menu->addAction(QStringLiteral("Alpha Checkerboard"));
    act_alpha->setCheckable(true);
    view_menu->addSeparator();
    auto* act_split = view_menu->addAction(QStringLiteral("Toggle Vertical / Horizontal Split"));
    auto* act_drawer = view_menu->addAction(QStringLiteral("Toggle Tool Drawer"));
    auto* act_p_sliders = view_menu->addAction(QStringLiteral("Show Sliders Drawer"));
    auto* act_p_inspect = view_menu->addAction(QStringLiteral("Show Inspector Drawer"));
    auto* act_p_scopes = view_menu->addAction(QStringLiteral("Show GPU Scopes Drawer"));
    auto* act_p_crop = view_menu->addAction(QStringLiteral("Show Crop / Trim / Bookmarks Drawer"));
    auto* act_p_diag = view_menu->addAction(QStringLiteral("Show Diagnostics & Filter Graph"));
    auto* act_p_macros = view_menu->addAction(QStringLiteral("Show Lua Macros & CLI Encoder"));
    view_menu->addSeparator();
    auto* act_theme = view_menu->addAction(QStringLiteral("Toggle Dark / Light Theme"));

    registerAction(engine::ActionId::ViewToggleFocus, act_focus);
    registerAction(engine::ActionId::ViewZoomFit, act_fit);
    registerAction(engine::ActionId::ViewZoom100, act_100);
    registerAction(engine::ActionId::ViewToggleSplit, act_split);
    registerAction(engine::ActionId::ViewToggleDrawer, act_drawer);
    registerAction(engine::ActionId::ViewToggleTheme, act_theme);

    connect(act_split, &QAction::triggered, this, &MainWindow::toggleSplitOrientation);
    connect(act_drawer, &QAction::triggered, drawer_, &ToolDrawer::toggleCollapsed);
    connect(act_p_sliders, &QAction::triggered, this, [this]() { drawer_->openPage(page_sliders_); });
    connect(act_p_inspect, &QAction::triggered, this, [this]() { drawer_->openPage(page_inspector_); });
    connect(act_p_scopes, &QAction::triggered, this, [this]() { drawer_->openPage(page_scopes_); });
    connect(act_p_crop, &QAction::triggered, this, [this]() { drawer_->openPage(page_crop_trim_); });
    connect(act_p_diag, &QAction::triggered, this, [this]() { drawer_->openPage(page_diagnostics_); });
    connect(act_p_macros, &QAction::triggered, this, [this]() { drawer_->openPage(page_macros_); });

    connect(act_fit, &QAction::triggered, this, [this]() { preview_->viewport()->setFitToWindow(); });
    connect(act_100, &QAction::triggered, this,
            [this]() { preview_->viewport()->setZoomPercent(100.0); });
    connect(act_grid, &QAction::toggled, this, [this](bool on) {
        auto st = preview_->viewport()->viewportState();
        st.show_pixel_grid = on;
        preview_->viewport()->setViewportState(st);
    });
    connect(act_alpha, &QAction::toggled, this, [this](bool on) {
        auto st = preview_->viewport()->viewportState();
        st.colorimetry.show_alpha_checkerboard = on;
        preview_->viewport()->setViewportState(st);
    });
    connect(act_theme, &QAction::triggered, this, [this]() {
        applyTheme(theme_ == AppTheme::Dark ? AppTheme::Light : AppTheme::Dark);
        const bool dark = (theme_ == AppTheme::Dark);
        saveSettingsPatch([dark](engine::AppSettings& s) { s.editor.dark_theme = dark; });
    });

    auto* cmp_menu = menuBar()->addMenu(QStringLiteral("&Compare"));
    auto* act_pin = cmp_menu->addAction(QStringLiteral("Pin Active Tab as Compare &B"));
    auto* act_clr = cmp_menu->addAction(QStringLiteral("&Clear Compare B"));
    cmp_menu->addSeparator();
    auto* act_cmp_single = cmp_menu->addAction(QStringLiteral("Single View"));
    auto* act_cmp_wipe = cmp_menu->addAction(QStringLiteral("Split &Wipe"));
    auto* act_cmp_sbs = cmp_menu->addAction(QStringLiteral("Side-by-&Side"));
    auto* act_cmp_diff = cmp_menu->addAction(QStringLiteral("&Difference Heatmap"));
    cmp_menu->addSeparator();
    auto* act_cmp_orient = cmp_menu->addAction(QStringLiteral("Toggle &Vertical / Horizontal Wipe"));
    auto* act_cmp_swap = cmp_menu->addAction(QStringLiteral("Swap Compare A && B"));
    auto* act_cmp_center = cmp_menu->addAction(QStringLiteral("Center Split Wipe (50%)"));

    registerAction(engine::ActionId::ToolsCompareWipe, act_cmp_wipe);
    registerAction(engine::ActionId::ToolsCompareSwap, act_cmp_swap);

    connect(act_pin, &QAction::triggered, this, &MainWindow::pinActiveTabAsCompare);
    connect(act_clr, &QAction::triggered, this, &MainWindow::clearCompareTab);
    connect(act_cmp_single, &QAction::triggered, this,
            [this]() { setCompareMode(render::CompareMode::Single); });
    connect(act_cmp_wipe, &QAction::triggered, this,
            [this]() { setCompareMode(render::CompareMode::SplitWipe); });
    connect(act_cmp_sbs, &QAction::triggered, this,
            [this]() { setCompareMode(render::CompareMode::SideBySide); });
    connect(act_cmp_diff, &QAction::triggered, this,
            [this]() { setCompareMode(render::CompareMode::DiffHeatmap); });
    connect(act_cmp_orient, &QAction::triggered, this,
            [this]() { preview_->viewport()->toggleSplitOrientation(); });
    connect(act_cmp_swap, &QAction::triggered, this,
            [this]() { preview_->viewport()->toggleSplitSwap(); });
    connect(act_cmp_center, &QAction::triggered, this,
            [this]() { preview_->viewport()->resetSplitWipeCenter(); });

    auto* tools_menu = menuBar()->addMenu(QStringLiteral("&Tools"));
    auto* act_palette = tools_menu->addAction(QStringLiteral("&Command Palette..."));
    tools_menu->addSeparator();
    act_resize_calc_ = tools_menu->addAction(QStringLiteral("Resize &Calculator..."));
    act_audio_trim_ = tools_menu->addAction(QStringLiteral("&Audio Trim Helper..."));
    auto* act_ext_templates =
        tools_menu->addAction(QStringLiteral("&Extension-Based Templates..."));

    registerAction(engine::ActionId::ToolsCommandPalette, act_palette);
    registerAction(engine::ActionId::ToolsResizeCalc, act_resize_calc_);
    registerAction(engine::ActionId::ToolsAudioTrim, act_audio_trim_);
    tools_menu->addSeparator();
    auto* act_plugins = tools_menu->addAction(QStringLiteral("&Plugin && Function Catalog..."));
    auto* act_rescan = tools_menu->addAction(QStringLiteral("&Rescan AviSynth+ Plugins"));
    auto* act_graph = tools_menu->addAction(QStringLiteral("Dump &Filter Graph"));
    tools_menu->addSeparator();
    act_isolate_tab_ =
        tools_menu->addAction(QStringLiteral("&Isolate Active Tab in Worker Process"));
    act_isolate_tab_->setCheckable(true);
    act_respawn_worker_ = tools_menu->addAction(QStringLiteral("Restart Isolated &Worker"));
    act_respawn_worker_->setEnabled(false);
    tools_menu->addSeparator();
    auto* act_updates = tools_menu->addAction(QStringLiteral("Check for &Updates..."));
    connect(act_palette, &QAction::triggered, this, &MainWindow::openCommandPalette);
    connect(act_resize_calc_, &QAction::triggered, this, &MainWindow::openResizeCalculator);
    connect(act_audio_trim_, &QAction::triggered, this, &MainWindow::openAudioTrimHelper);
    connect(act_ext_templates, &QAction::triggered, this,
            &MainWindow::openExtensionTemplatesDialog);
    connect(act_plugins, &QAction::triggered, this, &MainWindow::openPluginManagerDialog);
    connect(act_rescan, &QAction::triggered, this, &MainWindow::rescanPluginCatalogAsync);
    connect(act_graph, &QAction::triggered, this, [this]() {
        if (isEmptyState()) return;
        drawer_->openPage(page_diagnostics_);
        requestFilterGraphAsync(0);
    });
    connect(act_isolate_tab_, &QAction::triggered, this, [this](bool checked) {
        if (isEmptyState()) return;
        const auto mode = checked ? engine::PluginIsolationMode::OutOfProcess
                                  : engine::PluginIsolationMode::InProcess;
        tabs_->setTabIsolationMode(tabs_->activeIndex(), mode);
        act_respawn_worker_->setEnabled(checked);
        updateStatusClipInfo();
        flashStatusMessage(checked ? QStringLiteral("Tab isolated in AvsPrismWorker.exe")
                                   : QStringLiteral("Tab switched to In-Process zero-copy mode"));
    });
    connect(act_respawn_worker_, &QAction::triggered, this, [this]() {
        if (isEmptyState()) return;
        tabs_->respawnTabWorker(tabs_->activeIndex());
        flashStatusMessage(QStringLiteral("Restarted isolated AvsPrismWorker.exe"));
    });
    connect(act_updates, &QAction::triggered, this,
            [this]() { openSettingsDialog(SettingsPage::Updates, /*auto_check_updates=*/true); });
}

void MainWindow::buildLayout() {
    auto* central = new QWidget(this);
    auto* outer_lay = new QHBoxLayout(central);
    outer_lay->setContentsMargins(0, 0, 0, 0);
    outer_lay->setSpacing(0);

    // Main Vertical Workspace: TabStrip -> Editor (TOP) / Video Preview (BOTTOM)
    auto* workspace = new QWidget(central);
    auto* ws_lay = new QVBoxLayout(workspace);
    ws_lay->setContentsMargins(0, 0, 0, 0);
    ws_lay->setSpacing(0);

    auto* tab_strip = new QFrame(workspace);
    tab_strip->setObjectName(QStringLiteral("TabStrip"));
    tab_strip->setFixedHeight(38);
    auto* tab_lay = new QHBoxLayout(tab_strip);
    tab_lay->setContentsMargins(8, 3, 8, 0);
    tab_lay->setSpacing(5);

    tab_bar_ = new QTabBar(tab_strip);
    tab_bar_->setDocumentMode(true);
    tab_bar_->setDrawBase(false);
    tab_bar_->setTabsClosable(false);
    tab_bar_->setMovable(false);
    tab_bar_->setExpanding(false);
    tab_bar_->setUsesScrollButtons(false);
    tab_bar_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    tab_lay->addWidget(tab_bar_);

    btn_new_tab_ = new QToolButton(tab_strip);
    btn_new_tab_->setProperty("iconOnly", true);
    btn_new_tab_->setFixedSize(26, 26);
    btn_new_tab_->setToolTip(QStringLiteral("New Script Tab (Ctrl+N)"));
    tab_lay->addWidget(btn_new_tab_);
    tab_lay->addStretch(1);

    btn_reload_ = new QToolButton(tab_strip);
    btn_reload_->setProperty("compact", true);
    btn_reload_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btn_reload_->setText(QStringLiteral("Reload"));
    btn_reload_->setToolTip(QStringLiteral("Compile & Reload Preview (F5)"));
    tab_lay->addWidget(btn_reload_);

    btn_auto_reload_ = new QToolButton(tab_strip);
    btn_auto_reload_->setProperty("compact", true);
    btn_auto_reload_->setCheckable(true);
    btn_auto_reload_->setText(QStringLiteral("Auto"));
    btn_auto_reload_->setToolTip(QStringLiteral("Auto-reload preview on script edits"));
    tab_lay->addWidget(btn_auto_reload_);

    auto* tab_sep = new QFrame(tab_strip);
    tab_sep->setFrameShape(QFrame::VLine);
    tab_sep->setFixedHeight(16);
    tab_sep->setStyleSheet(QStringLiteral("color: rgba(128, 140, 160, 70);"));
    tab_lay->addWidget(tab_sep);

    btn_split_ = new QToolButton(tab_strip);
    btn_split_->setProperty("iconOnly", true);
    btn_split_->setFixedSize(28, 26);
    btn_split_->setToolTip(QStringLiteral("Toggle Editor Above/Below vs Left/Right"));
    tab_lay->addWidget(btn_split_);

    btn_theme_ = new QToolButton(tab_strip);
    btn_theme_->setProperty("iconOnly", true);
    btn_theme_->setFixedSize(28, 26);
    btn_theme_->setToolTip(QStringLiteral("Switch Dark / Light Theme"));
    tab_lay->addWidget(btn_theme_);

    btn_palette_ = new QToolButton(tab_strip);
    btn_palette_->setProperty("iconOnly", true);
    btn_palette_->setFixedSize(28, 26);
    btn_palette_->setToolTip(QStringLiteral("Command Palette (Ctrl+Shift+P)"));
    tab_lay->addWidget(btn_palette_);

    btn_settings_ = new QToolButton(tab_strip);
    btn_settings_->setProperty("iconOnly", true);
    btn_settings_->setFixedSize(28, 26);
    btn_settings_->setToolTip(QStringLiteral("Settings (Ctrl+,)"));
    tab_lay->addWidget(btn_settings_);

    // Stacked workspace: Page 0 = Active Editor + Preview Splitter, Page 1 = Empty State
    workspace_stack_ = new QStackedWidget(workspace);

    // Primary Vertical Splitter: Editor ABOVE (36%), Video Preview BELOW (64%)
    splitter_ = new QSplitter(Qt::Vertical, workspace_stack_);
    splitter_->setChildrenCollapsible(false);

    editor_ = new EditorPane(splitter_);
    editor_->setAutocompleteEngine(&autocomplete_);
    editor_->setFunctionDocs(&function_docs_);
    editor_->setOpenBufferReader(
        [this](const std::filesystem::path& path) -> std::optional<std::string> {
            const int idx = findOpenTabByPath(path);
            if (idx < 0) {
                return std::nullopt;
            }
            if (idx == tabs_->activeIndex()) {
                return editor_->utf8Text();
            }
            if (const auto* t = tabs_->tabAt(idx)) {
                return t->script_text.toStdString();
            }
            return std::nullopt;
        });
    preview_ = new PreviewPane(d3d_device_, splitter_);

    splitter_->addWidget(editor_);
    splitter_->addWidget(preview_);
    splitter_->setStretchFactor(0, 2);
    splitter_->setStretchFactor(1, 3);
    splitter_->setSizes({310, 560});

    empty_state_ = new EmptyStateWidget(workspace_stack_);
    workspace_stack_->addWidget(splitter_);
    workspace_stack_->addWidget(empty_state_);
    workspace_stack_->setCurrentWidget(splitter_);

    ws_lay->addWidget(tab_strip);
    ws_lay->addWidget(workspace_stack_, 1);

    // Collapsible Right ToolDrawer + Activity Rail
    drawer_ = new ToolDrawer(central);
    slider_panel_ = new SliderPanel(drawer_);
    slider_panel_->setCatalogSource(&autocomplete_, &function_docs_);
    inspector_ = new InspectorPanel(drawer_);
    scope_panel_ = new ScopePanel(d3d_device_, drawer_);
    crop_trim_ = new CropTrimPanel(drawer_);
    diagnostics_ = new DiagnosticsPanel(drawer_);
    macro_panel_ = new MacroPanel(drawer_);

    page_sliders_ = drawer_->addPage(QStringLiteral("Sliders"), QStringLiteral("User Sliders & Toggles"),
                                     kSlidersSvg, slider_panel_);
    page_inspector_ = drawer_->addPage(QStringLiteral("Inspector"),
                                       QStringLiteral("Clip Info, Pixel Probe & Frame Properties"),
                                       kInspectSvg, inspector_);
    page_scopes_ = drawer_->addPage(QStringLiteral("GPU Scopes"),
                                    QStringLiteral("DirectCompute Histogram, Waveform & Vectorscope"),
                                    kScopeSvg, scope_panel_);
    page_crop_trim_ = drawer_->addPage(QStringLiteral("Crop & Trim"),
                                       QStringLiteral("Crop, GPU Autocrop, Trim Ranges & Bookmarks"),
                                       kCropSvg, crop_trim_);
    page_diagnostics_ = drawer_->addPage(QStringLiteral("Diagnostics"),
                                         QStringLiteral("Errors & AviSynth+ Filter Graph"),
                                         kDiagSvg, diagnostics_);
    page_macros_ = drawer_->addPage(QStringLiteral("Macros & CLI"),
                                    QStringLiteral("Lua 5.4 Macros & External Encoder Runner"),
                                    kMacroSvg, macro_panel_);
    drawer_->openPage(page_sliders_);

    outer_lay->addWidget(workspace, 1);
    outer_lay->addWidget(drawer_);
    setCentralWidget(central);

    status_avs_ = new QLabel(this);
    status_gpu_ = new QLabel(this);
    status_gpu_->setProperty("role", "muted");
    status_clip_ = new QLabel(this);

    status_activity_ = new QLabel(QStringLiteral("Ready"), this);
    status_activity_->setProperty("role", "muted");
    status_activity_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    status_activity_->setContentsMargins(6, 0, 4, 0);

    status_progress_ = new QProgressBar(this);
    status_progress_->setObjectName(QStringLiteral("ActivityBar"));
    status_progress_->setTextVisible(false);
    status_progress_->setRange(0, 100);
    status_progress_->setValue(0);
    status_progress_->setToolTip(QStringLiteral("Background engine & filter activity status"));

    status_pixel_ = new QLabel(this);
    status_pixel_->setProperty("role", "mono");
    status_pixel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    status_pixel_->setContentsMargins(6, 0, 6, 0);
    status_pixel_->hide();

    status_cursor_ = new QLabel(QStringLiteral("Ln 1, Col 1"), this);
    status_cursor_->setProperty("role", "mono");
    status_cursor_->setMinimumWidth(80);
    status_cursor_->setAlignment(Qt::AlignCenter);

    status_update_btn_ = new QToolButton(this);
    status_update_btn_->setFixedHeight(20);
    status_update_btn_->setToolTip(QStringLiteral("A new AvsPrism release is available — click to update"));
    status_update_btn_->hide();

    status_focus_btn_ = new QToolButton(this);
    status_focus_btn_->setFixedHeight(20);
    status_focus_btn_->setToolTip(QStringLiteral("Active keyboard focus — click or press F6 to switch"));
    updateFocusBadge(false);

    statusBar()->setContentsMargins(8, 1, 8, 1);
    statusBar()->addWidget(status_avs_);
    statusBar()->addWidget(status_gpu_);
    statusBar()->addWidget(status_clip_, 1);
    statusBar()->addPermanentWidget(status_activity_);
    statusBar()->addPermanentWidget(status_progress_);
    statusBar()->addPermanentWidget(status_pixel_);
    statusBar()->addPermanentWidget(status_cursor_);
    statusBar()->addPermanentWidget(status_update_btn_);
    statusBar()->addPermanentWidget(status_focus_btn_);

    updateStatusAvsLabel(0, 0);
    if (d3d_device_) {
        status_gpu_->setText(
            QStringLiteral("  \u2022  %1").arg(QString::fromUtf8(d3d_device_->adapterName())));
    }
}

void MainWindow::connectSignals() {
    connect(tab_bar_, &QTabBar::currentChanged, this, &MainWindow::onActiveTabChanged);
    connect(btn_new_tab_, &QToolButton::clicked, this, [this]() {
        newTab(QStringLiteral("Untitled %1.avs").arg(tabs_->count() + 1),
               QStringLiteral("BlankClip(length=240, width=1280, height=720, pixel_type=\"YV12\")\n"));
    });
    connect(empty_state_, &EmptyStateWidget::newScriptRequested, this, [this]() {
        newTab(QStringLiteral("Untitled %1.avs").arg(tabs_->count() + 1),
               QStringLiteral("BlankClip(length=240, width=1280, height=720, pixel_type=\"YV12\")\n"));
    });
    connect(empty_state_, &EmptyStateWidget::openScriptRequested, this,
            &MainWindow::openFileDialog);
    connect(empty_state_, &EmptyStateWidget::filesDropped, this, [this](const QStringList& paths) {
        handleDroppedFiles(paths, FileDropTarget::Workspace);
    });
    connect(btn_reload_, &QToolButton::clicked, this, &MainWindow::reloadActiveTab);
    connect(btn_auto_reload_, &QToolButton::toggled, this, [this](bool on) {
        auto_reload_ = on;
        saveSettingsPatch([on](engine::AppSettings& s) { s.video.auto_refresh_on_edit = on; });
    });
    connect(btn_split_, &QToolButton::clicked, this, &MainWindow::toggleSplitOrientation);
    connect(btn_theme_, &QToolButton::clicked, this, [this]() {
        applyTheme(theme_ == AppTheme::Dark ? AppTheme::Light : AppTheme::Dark);
        const bool dark = (theme_ == AppTheme::Dark);
        saveSettingsPatch([dark](engine::AppSettings& s) { s.editor.dark_theme = dark; });
    });
    connect(btn_palette_, &QToolButton::clicked, this, &MainWindow::openCommandPalette);
    connect(btn_settings_, &QToolButton::clicked, this,
            [this]() { openSettingsDialog(SettingsPage::Video); });
    connect(status_update_btn_, &QToolButton::clicked, this,
            [this]() { openSettingsDialog(SettingsPage::Updates, /*auto_check_updates=*/true); });
    connect(status_focus_btn_, &QToolButton::clicked, this, &MainWindow::toggleFocusBetweenPanes);

    connect(editor_, &EditorPane::textChanged, this, [this]() {
        if (syncing_editor_) {
            return;
        }
        if (auto* tab = tabs_->activeTab()) {
            tab->script_text = editor_->text();
            tab->script_modified_since_compile = true;
            if (!tab->dirty) {
                tab->dirty = true;
                refreshTabTitle(tabs_->activeIndex());
            }
            slider_panel_->syncFromScript(tab->script_text);
        }
        if (auto_reload_) {
            debounce_timer_->start();
        }
    });
    connect(editor_, &EditorPane::appShortcutRequested, this, &MainWindow::handleEditorShortcut);
    connect(editor_, &EditorPane::actionTriggered, this, &MainWindow::dispatchAction);
    connect(editor_, &EditorPane::escapeToPreviewRequested, preview_, &PreviewPane::focusPreview);
    connect(editor_, &EditorPane::focusGained, this, [this]() { updateFocusBadge(false); });
    connect(editor_, &EditorPane::filesDropped, this,
            [this](const QStringList& paths, std::size_t off) {
                handleDroppedFiles(paths, FileDropTarget::Editor, off);
            });
    connect(editor_, &EditorPane::gotoDefinitionRequested, this, &MainWindow::gotoDefinitionAt);
    connect(editor_, &EditorPane::externalReloadRequested, this,
            &MainWindow::acceptPendingExternalReload);
    connect(editor_, &EditorPane::externalDismissRequested, this,
            &MainWindow::dismissPendingExternalReload);
    connect(editor_, &EditorPane::cursorPositionChanged, this, [this](int line, int col) {
        status_cursor_->setText(QStringLiteral("Ln %1, Col %2").arg(line).arg(col));
    });

    connect(preview_, &PreviewPane::focusEditorRequested, editor_, &EditorPane::focusEditor);
    connect(preview_, &PreviewPane::selectTabRequested, this, &MainWindow::selectTab);
    connect(preview_, &PreviewPane::previewFocusChanged, this, [this](bool focused) {
        if (focused) {
            updateFocusBadge(true);
        }
    });
    connect(preview_, &PreviewPane::previewClicked, this, [this]() {
        if (!settings_.video.refresh_on_preview_click) {
            return;
        }
        if (auto* tab = tabs_->activeTab(); tab != nullptr && tab->script_modified_since_compile) {
            debounce_timer_->stop();
            reloadActiveTab();
        }
    });
    connect(preview_, &PreviewPane::contextMenuRequested, this, &MainWindow::showVideoContextMenu);
    connect(preview_, &PreviewPane::clearCompareRequested, this, &MainWindow::clearCompareTab);
    connect(preview_, &PreviewPane::compareModeRequested, this, &MainWindow::setCompareMode);
    connect(preview_, &PreviewPane::filesDropped, this, [this](const QStringList& paths) {
        handleDroppedFiles(paths, FileDropTarget::Workspace);
    });
    connect(preview_, &PreviewPane::errorBannerClicked, this, [this]() {
        auto* tab = tabs_->activeTab();
        if (tab == nullptr) {
            return;
        }
        if (tab->worker_crashed) {
            if (tab->worker_auto_respawned) {
                reloadActiveTab();
            } else {
                tabs_->respawnTabWorker(tabs_->activeIndex());
            }
            return;
        }
        if (tab->last_error.has_value()) {
            if (tab->last_error->line > 0) {
                editor_->gotoLineColumn(tab->last_error->line, std::max(1, tab->last_error->column));
            } else {
                drawer_->openPage(page_diagnostics_);
            }
        }
    });

    connect(slider_panel_, &SliderPanel::scriptUpdated, this,
            [this](const QString& updated, bool compile_now) {
                syncing_editor_ = true;
                editor_->setTextPreservingState(updated);
                syncing_editor_ = false;
                if (auto* tab = tabs_->activeTab()) {
                    tab->script_text = updated;
                    if (!compile_now) {
                        tab->script_modified_since_compile = true;
                    }
                    if (!tab->dirty) {
                        tab->dirty = true;
                        refreshTabTitle(tabs_->activeIndex());
                    }
                }
                if (compile_now) {
                    reloadActiveTab();
                }
            });
    connect(slider_panel_, &SliderPanel::insertSnippetRequested, this, [this](const QString& snip) {
        if (isEmptyState()) return;
        editor_->insertTextAtCursor(snip);
        slider_panel_->syncFromScript(editor_->text(), true);
    });
    connect(scope_panel_, &ScopePanel::applyAutocropRequested, this,
            [this](const render::AutocropRect& rect) {
                if (isEmptyState()) return;
                crop_trim_->applyAutocropRect(rect);
                editor_->insertTextAtCursor(QString::fromStdString(rect.formatAvsCrop()) +
                                            QLatin1Char('\n'));
            });
    connect(crop_trim_, &CropTrimPanel::insertSnippetRequested, this, [this](const QString& snip) {
        if (!isEmptyState()) editor_->insertTextAtCursor(snip);
    });
    connect(crop_trim_, &CropTrimPanel::seekRequested, preview_, &PreviewPane::jumpToFrame);
    connect(crop_trim_, &CropTrimPanel::gpuAutocropRequested, this, &MainWindow::runGpuAutocrop);
    connect(crop_trim_, &CropTrimPanel::openCropEditorRequested, this, &MainWindow::openCropEditor);
    connect(crop_trim_, &CropTrimPanel::openAudioTrimRequested, this,
            &MainWindow::openAudioTrimHelper);
    connect(audio_playhead_timer_, &QTimer::timeout, this, [this]() {
        if (!audio_loop_active_ || audio_trim_ == nullptr) {
            return;
        }
        const auto win = audio_trim_->currentLoopWindow();
        const double clk = audio_engine_.playbackClockSeconds();
        if (win.isValid() && clk >= 0.0) {
            const double span = std::max(1e-6, win.end_seconds - win.start_seconds);
            const double pause_s = static_cast<double>(audio_trim_->loopPauseMs()) / 1000.0;
            const double cycle = span + pause_s;
            const double pos_in_cycle = std::fmod(std::max(0.0, clk - win.start_seconds), cycle);
            audio_trim_->setPlayheadSeconds(pos_in_cycle <= span ? (win.start_seconds + pos_in_cycle)
                                                                 : -1.0);
        }
    });
    connect(preview_->viewport(), &VideoViewport::cropMarginsChanged, this,
            [this](int l, int t, int r, int b) {
                if (crop_editor_ != nullptr && crop_editor_->isVisible()) {
                    crop_editor_->setMargins({l, t, r, b}, /*emit_signal=*/false);
                }
            });
    connect(crop_trim_, &CropTrimPanel::timelineMarkersChanged, this,
            [this](const std::vector<int>& bookmarks, const std::vector<engine::TrimRange>& trims) {
                preview_->timeline()->setBookmarks(bookmarks);
                preview_->timeline()->setTrimRanges(trims);
            });
    connect(diagnostics_, &DiagnosticsPanel::errorActivated, editor_, &EditorPane::gotoLineColumn);
    connect(diagnostics_, &DiagnosticsPanel::filterGraphRequested, this,
            &MainWindow::requestFilterGraphAsync);
    connect(debounce_timer_, &QTimer::timeout, this, &MainWindow::reloadActiveTab);
    connect(autosave_timer_, &QTimer::timeout, this, &MainWindow::saveSessionSnapshot);
    connect(activity_timer_, &QTimer::timeout, this, &MainWindow::refreshActivityBar);
    connect(flash_timer_, &QTimer::timeout, this, [this]() {
        flash_message_.clear();
        refreshActivityBar();
    });
    connect(macro_panel_, &MacroPanel::cliToolBusyChanged, this,
            [this](bool running, const QString& label) {
                if (running) {
                    beginActivity("cli_tool", label);
                } else {
                    endActivity("cli_tool");
                }
            });
    connect(preview_, &PreviewPane::seekRequested, tabs_, &TabManager::seekActive);
    connect(preview_, &PreviewPane::userScrubbed, this, [this](int frame) {
        if (audio_engine_.isRunning()) {
            if (auto* tab = tabs_->activeTab(); tab && tab->clip_info && tab->clip_info->has_audio) {
                const double sec = preview_->playback().frameToSeconds(frame);
                audio_engine_.seekSamples(
                    static_cast<std::int64_t>(std::llround(sec * tab->clip_info->audio_sample_rate)));
            }
        }
    });
    connect(preview_, &PreviewPane::playbackStateChanged, this, &MainWindow::syncAudioPlayback);
    connect(preview_->transport(), &TransportBar::muteToggled, this,
            [this](bool m) { audio_engine_.setMuted(m); });
    connect(preview_->transport(), &TransportBar::volumeChanged, this,
            [this](float v) { audio_engine_.setVolume(v); });

    macro_panel_->setMacroCallbacks({
        .get_text = [this]() { return editor_->utf8Text(); },
        .set_text = [this](const std::string& s) { editor_->setTextPreservingState(QString::fromUtf8(s)); },
        .insert_text = [this](const std::string& s) { editor_->insertTextAtCursor(QString::fromUtf8(s)); },
        .get_frame = [this]() { return preview_->timeline()->currentFrame(); },
        .seek = [this](int f) { preview_->jumpToFrame(f); },
        .get_clip_info =
            [this]() -> std::optional<avs::ClipInfo> {
                auto* t = tabs_->activeTab();
                return t ? t->clip_info : std::nullopt;
            },
        .get_current_frame =
            [this]() -> std::shared_ptr<const avs::FrameBuffer> {
                auto* t = tabs_->activeTab();
                return t ? t->last_frame : nullptr;
            },
        .toggle_bookmark =
            [this](int f, const std::string& title) {
                crop_trim_->bookmarkManager().toggleBookmark(f, title);
                std::vector<int> bms;
                for (const auto& b : crop_trim_->bookmarkManager().bookmarks()) {
                    bms.push_back(b.frame);
                }
                preview_->timeline()->setBookmarks(std::move(bms));
            },
        .add_trim =
            [this](int a, int b) {
                crop_trim_->bookmarkManager().addTrimRange(a, b);
                preview_->timeline()->setTrimRanges(crop_trim_->bookmarkManager().trimRanges());
            },
        .reload = [this]() { reloadActiveTab(); },
    });
    macro_panel_->setCliVariablesProvider([this]() {
        scripting::CliToolVariables v;
        if (auto* t = tabs_->activeTab()) {
            v.script_path = t->file_path;
            if (t->clip_info.has_value()) {
                v.width = t->clip_info->width;
                v.height = t->clip_info->height;
                v.num_frames = t->clip_info->num_frames;
                v.fps = t->clip_info->fps();
            }
        }
        return v;
    });

    connect(preview_->viewport(), &VideoViewport::pixelHovered, this,
            [this](int x, int y, const avs::PixelSample& s, const avs::PixelFormatInfo& fmt) {
                if (!s.valid) {
                    status_pixel_->clear();
                    status_pixel_->hide();
                    return;
                }
                const char* labels = (fmt.family == avs::ColorFamily::Rgb) ? "RGBA" : "YUVA";
                QString txt = QStringLiteral("(%1,%2) ").arg(x).arg(y);
                for (int i = 0; i < s.component_count; ++i) {
                    if (s.is_float) {
                        txt += QStringLiteral("%1:%2 ")
                                   .arg(QLatin1Char(labels[i]))
                                   .arg(s.float_values[static_cast<std::size_t>(i)], 0, 'f', 3);
                    } else {
                        txt += QStringLiteral("%1:%2 ")
                                   .arg(QLatin1Char(labels[i]))
                                   .arg(s.int_values[static_cast<std::size_t>(i)]);
                    }
                }
                status_pixel_->setText(txt.trimmed());
                status_pixel_->show();
                inspector_->setPixelProbe(x, y, s, fmt);
            });
    connect(preview_->viewport(), &VideoViewport::pixelHoverLeft, this, [this]() {
        status_pixel_->clear();
        status_pixel_->hide();
        inspector_->clearPixelProbe();
    });

    connect(tabs_, &TabManager::tabCompiled, this,
            [this](int tab_id, const engine::CompileOutcome& outcome) {
                if (!outcome.discovered_plugins.empty()) {
                    autocomplete_.mergeSignatures(outcome.discovered_plugins);
                    editor_->setCatalogFunctions(autocomplete_.snapshotCatalog());
                    last_plugin_count_ += outcome.discovered_plugins.size();
                    updateStatusAvsLabel(last_plugin_count_, last_internal_count_);
                    emit catalogUpdated();
                }
                auto* active = tabs_->activeTab();
                if (active == nullptr || active->id != tab_id) {
                    return;
                }
                preview_->viewport()->clearErrorBanner();
                editor_->clearErrorSquiggle();
                drawer_->setPageAlertBadge(page_diagnostics_, false);
                if (outcome.clip_info.has_value()) {
                    diagnostics_->clearDiagnostics();
                    const auto& ci = *outcome.clip_info;
                    preview_->configureClip(ci.num_frames, ci.fps_num, ci.fps_den);
                    inspector_->setClipInfo(outcome.clip_info);
                    crop_trim_->setFrameContext(ci.width, ci.height, ci.num_frames, ci.fps());
                    syncCropEditorContext();
                    syncResizeCalculatorContext();
                    syncAudioTrimContext();
                    if (user_requested_reload_) {
                        user_requested_reload_ = false;
                        if (settings_.video.focus_preview_on_refresh) {
                            preview_->focusPreview();
                        }
                    }
                } else {
                    user_requested_reload_ = false;
                    active->last_frame.reset();
                    preview_->viewport()->clearPrimaryFrame();
                    preview_->configureClip(0, 24000, 1001);
                    inspector_->setClipInfo(std::nullopt);
                    inspector_->setFrame(nullptr);
                    if (active->script_text.trimmed().isEmpty()) {
                        preview_->viewport()->clearErrorBanner();
                        diagnostics_->setInfoMessage(QStringLiteral(
                            "Empty script \u2014 write AviSynth+ code or open a source clip."));
                    } else {
                        const QString info = QStringLiteral("Script evaluated to %1 (no video clip)")
                                                 .arg(QString::fromUtf8(outcome.display_value));
                        preview_->viewport()->showErrorBanner(info, /*show_jump_button=*/false);
                        diagnostics_->setInfoMessage(info);
                    }
                }
                updateStatusClipInfo();
                updateTelemetryDisplay();
            });

    connect(tabs_, &TabManager::tabCompileFailed, this,
            [this](int tab_id, const avs::ScriptError& err) {
                auto* active = tabs_->activeTab();
                if (active == nullptr || active->id != tab_id) {
                    return;
                }
                if (active->worker_crashed) {
                    return;
                }
                QString msg = QString::fromUtf8(err.message);
                if (err.line > 0) {
                    msg = QStringLiteral("Line %1: %2").arg(err.line).arg(msg);
                }
                preview_->viewport()->showErrorBanner(msg);
                editor_->setErrorSquiggle(err.line, err.column, msg);
                diagnostics_->setScriptError(err);
                drawer_->setPageAlertBadge(page_diagnostics_, true);
            });

    connect(tabs_, &TabManager::tabFrameReady, this,
            [this](int tab_id, const engine::FrameDelivery& d) {
                if (auto* active = tabs_->activeTab(); active && active->id == tab_id) {
                    preview_->presentPrimaryFrame(d.frame_number, d.frame);
                    inspector_->setFrame(d.frame);
                    scope_panel_->updateFrame(d.frame,
                                              preview_->viewport()->viewportState().colorimetry);
                    crop_trim_->setCurrentFrame(d.frame_number);
                    if (audio_trim_ != nullptr && audio_trim_->isVisible()) {
                        audio_trim_->setCurrentFrame(d.frame_number);
                    }
                    updateTelemetryDisplay();
                }
                if (auto* cmp = tabs_->compareTab(); cmp && cmp->id == tab_id) {
                    preview_->presentCompareFrame(d.frame);
                }
            });

    connect(tabs_, &TabManager::tabFrameError, this,
            [this](int tab_id, int frame, const avs::ScriptError& err) {
                if (auto* active = tabs_->activeTab(); active && active->id == tab_id) {
                    if (active->worker_crashed) {
                        return;
                    }
                    preview_->viewport()->showErrorBanner(
                        QStringLiteral("Frame %1 error: %2")
                            .arg(frame)
                            .arg(QString::fromUtf8(err.message)));
                    diagnostics_->setScriptError(err);
                    drawer_->setPageAlertBadge(page_diagnostics_, true);
                }
            });

    connect(tabs_, &TabManager::tabWorkerCrashed, this,
            [this](int tab_id, const engine::WorkerCrashEvent& ev) {
                const QString detail = QString::fromUtf8(ev.detail);
                flashStatusMessage(QStringLiteral("Isolated worker crashed \u2014 host UI safe"),
                                   4000);
                auto* active = tabs_->activeTab();
                if (active == nullptr || active->id != tab_id) {
                    return;
                }
                const QString btn_txt = ev.auto_respawned ? QStringLiteral("Reload Tab")
                                                          : QStringLiteral("Respawn Worker");
                preview_->viewport()->showErrorBanner(detail, /*show_jump_button=*/true, btn_txt);
                diagnostics_->setScriptError(avs::ScriptError{.message = ev.detail});
                drawer_->setPageAlertBadge(page_diagnostics_, true);
            });

    connect(tabs_, &TabManager::tabCacheUpdated, this, [this](int tab_id) {
        if (auto* active = tabs_->activeTab(); active && active->id == tab_id && active->scheduler) {
            preview_->setCachedRanges(active->scheduler->cachedRanges());
            updateTelemetryDisplay();
        }
    });

    connect(tabs_, &TabManager::tabActivityChanged, this,
            [this](int tab_id, engine::SchedulerActivity act, int frame) {
                auto* active = tabs_->activeTab();
                if (active == nullptr || active->id != tab_id) {
                    return;
                }
                if (act == engine::SchedulerActivity::Compiling) {
                    endActivity("tab_decode");
                    beginActivity("tab_compile",
                                  QStringLiteral("Compiling / Indexing %1...").arg(active->title),
                                  /*delay_ms=*/0);
                } else if (act == engine::SchedulerActivity::Decoding) {
                    endActivity("tab_compile");
                    beginActivity("tab_decode",
                                  QStringLiteral("Rendering frame %1...").arg(frame),
                                  /*delay_ms=*/140);
                } else {
                    endActivity("tab_compile");
                    endActivity("tab_decode");
                }
            });
}

void MainWindow::attachTabCloseButton(int index) {
    const auto c = ThemeManager::colors(theme_);
    auto* close_btn = new QToolButton(tab_bar_);
    close_btn->setProperty("iconOnly", true);
    close_btn->setFixedSize(16, 16);
    close_btn->setIcon(ThemeManager::makeSvgIcon(kCloseSvg, c.text_muted, 11));
    close_btn->setToolTip(QStringLiteral("Close Tab (Ctrl+W)"));
    connect(close_btn, &QToolButton::clicked, this, [this, close_btn]() {
        for (int i = 0; i < tab_bar_->count(); ++i) {
            if (tab_bar_->tabButton(i, QTabBar::RightSide) == close_btn) {
                onTabCloseRequested(i);
                return;
            }
        }
    });
    tab_bar_->setTabButton(index, QTabBar::RightSide, close_btn);
}

void MainWindow::refreshTabTitle(int index) {
    if (const auto* t = tabs_->tabAt(index)) {
        const QString lbl = t->dirty ? (QStringLiteral("\u2022 ") + t->title) : t->title;
        tab_bar_->setTabText(index, lbl);
    }
    refreshTabTooltips();
}

void MainWindow::newTab(const QString& title, const QString& script,
                        const std::filesystem::path& path) {
    exitEmptyState();
    const int idx = tabs_->createTab(title, script, path);
    {
        const QSignalBlocker b(tab_bar_);
        tab_bar_->addTab(title);
        attachTabCloseButton(idx);
        tab_bar_->setCurrentIndex(idx);
    }
    refreshTabTooltips();
    if (auto* tab = tabs_->tabAt(idx); tab != nullptr) {
        updateTabImports(*tab);
    }
    syncWatchedScriptFiles();
    onActiveTabChanged(idx);
    tabs_->compileTab(idx, script);
}

void MainWindow::openScriptFile(const std::filesystem::path& path) {
    const auto bytes = engine::ScriptFileWatcher::readFileBytesShared(path);
    if (!bytes.has_value()) {
        return;
    }
    script_watcher_.recordDiskContent(path, *bytes);
    const auto u8_name = path.filename().u8string();
    const QString title = QString::fromUtf8(reinterpret_cast<const char*>(u8_name.data()),
                                            static_cast<qsizetype>(u8_name.size()));
    newTab(title, QString::fromUtf8(*bytes), path);
}

void MainWindow::onActiveTabChanged(int index) {
    if (index < 0 || index >= tabs_->count()) {
        return;
    }
    const auto* prev_tab = tabs_->activeTab();
    const int prev_frame = (prev_tab != nullptr) ? prev_tab->current_frame : 0;
    const auto prev_clip = (prev_tab != nullptr) ? prev_tab->clip_info : std::nullopt;
    stopAudioTrimLoop();
    cancelAsyncAutocrop();
    if (preview_->playback().state() == engine::PlaybackState::Playing) {
        preview_->stopPlayback();
    }
    audio_engine_.stop();
    tabs_->setActiveIndex(index);
    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        return;
    }

    syncing_editor_ = true;
    editor_->setCurrentFilePath(tab->file_path);
    editor_->setText(tab->script_text);
    if (tab->pending_external_script.has_value()) {
        editor_->showExternalChangeBar(tab->title, tab->pending_external_conflict);
    } else {
        editor_->hideExternalChangeBar();
    }
    slider_panel_->syncFromScript(tab->script_text, true);
    if (settings_.sliders.auto_open_drawer &&
        !engine::SliderParser::parse(tab->script_text.toStdString()).empty()) {
        drawer_->openPage(page_sliders_);
    }
    syncing_editor_ = false;

    if (tab->clip_info.has_value()) {
        const auto& ci = *tab->clip_info;
        preview_->configureClip(ci.num_frames, ci.fps_num, ci.fps_den);
        inspector_->setClipInfo(tab->clip_info);
        crop_trim_->setFrameContext(ci.width, ci.height, ci.num_frames, ci.fps());
    } else {
        preview_->configureClip(0, 24000, 1001);
        inspector_->setClipInfo(std::nullopt);
        inspector_->setFrame(nullptr);
    }
    if (tab->worker_crashed) {
        const QString btn_txt = tab->worker_auto_respawned ? QStringLiteral("Reload Tab")
                                                           : QStringLiteral("Respawn Worker");
        preview_->viewport()->showErrorBanner(tab->worker_crash_detail, /*show_jump_button=*/true,
                                              btn_txt);
        editor_->clearErrorSquiggle();
        diagnostics_->setScriptError(
            avs::ScriptError{.message = tab->worker_crash_detail.toStdString()});
        drawer_->setPageAlertBadge(page_diagnostics_, true);
    } else if (tab->last_error.has_value()) {
        const QString msg = QString::fromUtf8(tab->last_error->message);
        preview_->viewport()->showErrorBanner(msg);
        editor_->setErrorSquiggle(tab->last_error->line, tab->last_error->column, msg);
        diagnostics_->setScriptError(*tab->last_error);
        drawer_->setPageAlertBadge(page_diagnostics_, true);
    } else {
        preview_->viewport()->clearErrorBanner();
        editor_->clearErrorSquiggle();
        diagnostics_->clearDiagnostics();
        drawer_->setPageAlertBadge(page_diagnostics_, false);
    }
    if (act_isolate_tab_ != nullptr && act_respawn_worker_ != nullptr) {
        const bool isolated = (tab->isolation_mode == engine::PluginIsolationMode::OutOfProcess);
        const QSignalBlocker b(act_isolate_tab_);
        act_isolate_tab_->setEnabled(true);
        act_isolate_tab_->setChecked(isolated);
        act_respawn_worker_->setEnabled(isolated);
    }
    if (tab->scheduler) {
        preview_->setCachedRanges(tab->scheduler->cachedRanges());
    }
    if (tab->last_frame) {
        preview_->viewport()->setPrimaryFrame(tab->last_frame);
        inspector_->setFrame(tab->last_frame);
        scope_panel_->updateFrame(tab->last_frame,
                                  preview_->viewport()->viewportState().colorimetry);
    } else {
        preview_->viewport()->clearPrimaryFrame();
    }
    if (tab->activity == engine::SchedulerActivity::Compiling) {
        beginActivity("tab_compile", QStringLiteral("Compiling / Indexing %1...").arg(tab->title));
    } else if (tab->activity == engine::SchedulerActivity::Decoding) {
        beginActivity("tab_decode", QStringLiteral("Rendering frame %1...").arg(tab->busy_frame),
                      140);
    } else {
        endActivity("tab_compile");
        endActivity("tab_decode");
    }
    int target_frame = tab->current_frame;
    if (settings_.video.shared_timeline && prev_tab != nullptr && prev_tab != tab) {
        bool share_ok = !settings_.video.shared_timeline_same_chars_only;
        if (!share_ok && prev_clip.has_value() && tab->clip_info.has_value()) {
            share_ok = (prev_clip->num_frames == tab->clip_info->num_frames &&
                        prev_clip->fps_num == tab->clip_info->fps_num &&
                        prev_clip->fps_den == tab->clip_info->fps_den);
        }
        if (share_ok) {
            target_frame = prev_frame;
        }
    }
    if (tab->clip_info.has_value() && tab->clip_info->num_frames > 0) {
        target_frame = std::clamp(target_frame, 0, tab->clip_info->num_frames - 1);
    }
    tabs_->seekActive(target_frame);
    syncCropEditorContext();
    syncResizeCalculatorContext();
    syncAudioTrimContext();
    syncCompareLabels();
    updateStatusClipInfo();
    updateTelemetryDisplay();
}

void MainWindow::onTabCloseRequested(int index) {
    if (index < 0 || index >= tabs_->count()) {
        return;
    }
    if (tabs_->compareIndex() == index) {
        clearCompareTab();
    }
    tabs_->closeTab(index);
    {
        const QSignalBlocker b(tab_bar_);
        tab_bar_->removeTab(index);
        if (tabs_->count() > 0) {
            tab_bar_->setCurrentIndex(tabs_->activeIndex());
        }
    }
    if (tabs_->count() == 0) {
        enterEmptyState();
        return;
    }
    refreshTabTooltips();
    syncWatchedScriptFiles();
    onActiveTabChanged(tabs_->activeIndex());
}

void MainWindow::enterEmptyState() {
    debounce_timer_->stop();
    closeCropEditor();
    closeAudioTrimHelper();
    if (act_crop_editor_ != nullptr) {
        act_crop_editor_->setEnabled(false);
    }
    if (act_audio_trim_ != nullptr) {
        act_audio_trim_->setEnabled(false);
    }
    if (preview_->playback().state() == engine::PlaybackState::Playing) {
        preview_->stopPlayback();
    }
    audio_engine_.stop();
    endActivity("tab_compile");
    endActivity("tab_decode");

    syncing_editor_ = true;
    editor_->setCurrentFilePath({});
    editor_->setText(QString());
    editor_->clearErrorSquiggle();
    editor_->hideExternalChangeBar();
    slider_panel_->syncFromScript(QString(), true);
    syncing_editor_ = false;
    syncWatchedScriptFiles();

    preview_->viewport()->clearPrimaryFrame();
    preview_->clearCompareFrame();
    preview_->viewport()->clearErrorBanner();
    preview_->setCachedRanges({});
    preview_->configureClip(0, 24000, 1001);
    preview_->setTelemetryText(QString());

    inspector_->setClipInfo(std::nullopt);
    inspector_->setFrame(nullptr);
    inspector_->clearPixelProbe();
    diagnostics_->clearDiagnostics();
    drawer_->setPageAlertBadge(page_diagnostics_, false);

    workspace_stack_->setCurrentWidget(empty_state_);
    btn_reload_->setEnabled(false);
    btn_split_->setEnabled(false);
    if (act_isolate_tab_ != nullptr && act_respawn_worker_ != nullptr) {
        const QSignalBlocker b(act_isolate_tab_);
        act_isolate_tab_->setChecked(false);
        act_isolate_tab_->setEnabled(false);
        act_respawn_worker_->setEnabled(false);
    }
    status_pixel_->hide();
    status_cursor_->clear();
    status_focus_btn_->hide();
    updateStatusClipInfo();
    empty_state_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::exitEmptyState() {
    if (workspace_stack_->currentWidget() != splitter_) {
        workspace_stack_->setCurrentWidget(splitter_);
    }
    if (act_crop_editor_ != nullptr) {
        act_crop_editor_->setEnabled(true);
    }
    if (act_audio_trim_ != nullptr) {
        act_audio_trim_->setEnabled(true);
    }
    btn_reload_->setEnabled(true);
    btn_split_->setEnabled(true);
    status_focus_btn_->show();
    if (status_cursor_->text().isEmpty()) {
        status_cursor_->setText(QStringLiteral("Ln 1, Col 1"));
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
        for (const QUrl& url : event->mimeData()->urls()) {
            if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()) {
                event->acceptProposedAction();
                return;
            }
        }
    }
    QMainWindow::dragEnterEvent(event);
}

void MainWindow::dropEvent(QDropEvent* event) {
    if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
        QStringList paths;
        for (const QUrl& url : event->mimeData()->urls()) {
            if (url.isLocalFile()) {
                const QString local = url.toLocalFile();
                if (QFileInfo(local).isFile()) {
                    paths.push_back(local);
                }
            }
        }
        if (!paths.isEmpty()) {
            event->acceptProposedAction();
            handleDroppedFiles(paths, FileDropTarget::Workspace);
            return;
        }
    }
    QMainWindow::dropEvent(event);
}

void MainWindow::openFileDialog() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this, QStringLiteral("Open AviSynth Script or Media File"), QString(),
        QStringLiteral(
            "AviSynth Scripts (*.avs *.avsi);;"
            "Media & Index Files (*.mkv *.mp4 *.avi *.m2ts *.ts *.mov *.mpg *.mpeg *.vob *.webm "
            "*.wmv *.flv *.d2v *.dga *.dgi *.y4m *.png *.jpg *.jpeg *.bmp *.tif *.tiff *.wav "
            "*.flac *.mp3);;"
            "All Files (*)"));
    if (files.isEmpty()) {
        return;
    }
    std::vector<std::filesystem::path> paths;
    paths.reserve(static_cast<std::size_t>(files.size()));
    for (const QString& f : files) {
        if (!f.isEmpty()) {
            paths.emplace_back(f.toStdWString());
        }
    }
    openInputFiles(paths);
}

void MainWindow::saveActiveTab(bool save_as) {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        return;
    }
    if (save_as || tab->file_path.empty()) {
        const QString file = QFileDialog::getSaveFileName(
            this, QStringLiteral("Save AviSynth Script"), tab->title,
            QStringLiteral("AviSynth Scripts (*.avs *.avsi);;All Files (*)"));
        if (file.isEmpty()) {
            return;
        }
        const QByteArray u8 = file.toUtf8();
        tab->file_path = std::filesystem::path(
            std::u8string(reinterpret_cast<const char8_t*>(u8.constData()), u8.size()));
        const auto fn = tab->file_path.filename().u8string();
        tab->title = QString::fromUtf8(reinterpret_cast<const char*>(fn.data()),
                                       static_cast<qsizetype>(fn.size()));
        tab_bar_->setTabText(tabs_->activeIndex(), tab->title);
    }

    const QByteArray utf8 = editor_->text().toUtf8();
    const std::string utf8_str(utf8.constData(), static_cast<std::size_t>(utf8.size()));
    script_watcher_.recordDiskContent(tab->file_path, utf8_str);
    {
        std::ofstream out(tab->file_path, std::ios::binary | std::ios::trunc);
        if (!out) {
            QMessageBox::warning(this, QStringLiteral("Save Failed"),
                                 QStringLiteral("Could not write script file."));
            return;
        }
        out.write(utf8.constData(), utf8.size());
    }
    script_watcher_.recordDiskContent(tab->file_path, utf8_str);
    tab->dirty = false;
    tab->pending_external_script.reset();
    tab->pending_external_conflict = false;
    editor_->hideExternalChangeBar();
    refreshTabTitle(tabs_->activeIndex());
    editor_->setCurrentFilePath(tab->file_path);
    updateTabImports(*tab);
    syncWatchedScriptFiles();
}

void MainWindow::reloadActiveTab() {
    if (auto* tab = tabs_->activeTab()) {
        user_requested_reload_ = true;
        tab->script_text = editor_->text();
        updateTabImports(*tab);
        syncWatchedScriptFiles();
        tabs_->compileTab(tabs_->activeIndex(), tab->script_text);
    }
}

void MainWindow::toggleSplitOrientation() {
    const bool to_horiz = (splitter_->orientation() == Qt::Vertical);
    splitter_->setOrientation(to_horiz ? Qt::Horizontal : Qt::Vertical);
    splitter_->setSizes(to_horiz ? QList<int>{520, 760} : QList<int>{310, 560});
    refreshChromeIcons();
    const bool vert = (splitter_->orientation() == Qt::Vertical);
    saveSettingsPatch([vert](engine::AppSettings& s) { s.editor.vertical_split = vert; });
}

void MainWindow::applyTheme(AppTheme theme) {
    theme_ = theme;
    if (auto* app = qobject_cast<QApplication*>(QApplication::instance())) {
        ThemeManager::apply(*app, theme_);
    }
    if (chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
    }
    preview_->applyTheme(theme_);
    editor_->applyTheme(theme_);
    empty_state_->applyTheme(theme_);
    drawer_->applyTheme(theme_);
    slider_panel_->applyTheme(theme_);
    if (crop_editor_ != nullptr) {
        crop_editor_->applyTheme(theme_);
    }
    if (resize_calc_ != nullptr) {
        resize_calc_->applyTheme(theme_);
    }
    if (audio_trim_ != nullptr) {
        audio_trim_->applyTheme(theme_);
    }
    refreshChromeIcons();
    updateFocusBadge(preview_->viewport()->hasPreviewFocus());
    refreshActivityBar();
}

void MainWindow::refreshChromeIcons() {
    const auto c = ThemeManager::colors(theme_);
    btn_new_tab_->setIcon(ThemeManager::makeSvgIcon(kPlusSvg, c.text_secondary, 14));
    btn_reload_->setIcon(ThemeManager::makeSvgIcon(kReloadSvg, c.accent, 14));
    btn_split_->setIcon(ThemeManager::makeSvgIcon(
        splitter_->orientation() == Qt::Vertical ? kSplitVertSvg : kSplitHorzSvg, c.text_secondary,
        15));
    btn_theme_->setIcon(ThemeManager::makeSvgIcon(
        theme_ == AppTheme::Dark ? kSunSvg : kMoonSvg, c.text_secondary, 15));
    btn_palette_->setIcon(ThemeManager::makeSvgIcon(kCmdSvg, c.text_secondary, 15));
    btn_settings_->setIcon(ThemeManager::makeSvgIcon(kGearSvg, c.text_secondary, 15));
    for (int i = 0; i < tab_bar_->count(); ++i) {
        if (auto* b = qobject_cast<QToolButton*>(tab_bar_->tabButton(i, QTabBar::RightSide))) {
            b->setIcon(ThemeManager::makeSvgIcon(kCloseSvg, c.text_muted, 11));
        }
    }
}

void MainWindow::rescanPluginCatalogAsync() {
    if (!avs_lib_) {
        return;
    }
    beginActivity("plugin_scan", QStringLiteral("Scanning AviSynth+ plugins..."));
    auto lib = avs_lib_;
    auto dirs = tabs_->autoloadDirs();
    bg_pool_.submit(engine::TaskPriority::Low, [this, lib = std::move(lib),
                                                dirs = std::move(dirs)](std::stop_token) {
        auto env_res = avs::AvsEnvironment::create(lib);
        if (!env_res.has_value()) {
            QMetaObject::invokeMethod(
                this, [this]() { endActivity("plugin_scan"); }, Qt::QueuedConnection);
            return;
        }
        for (const auto& d : dirs) {
            (void)(*env_res)->addAutoloadDir(d);
        }
        avs::PluginCatalog catalog;
        catalog.populateFromEnvironment(**env_res);
        std::vector<std::filesystem::path> sys_dirs;
        for (const auto& dir_str : (*env_res)->listAutoloadDirs()) {
            sys_dirs.emplace_back(std::u8string(
                reinterpret_cast<const char8_t*>(dir_str.data()), dir_str.size()));
        }
        const std::size_t plugins = catalog.pluginCount();
        const std::size_t internals = catalog.internalCount();

        QMetaObject::invokeMethod(
            this,
            [this, catalog = std::move(catalog), sys_dirs = std::move(sys_dirs), plugins,
             internals]() mutable {
                const auto prior = autocomplete_.snapshotCatalog();
                autocomplete_.setCatalog(std::move(catalog));
                autocomplete_.mergeSignatures(prior);
                editor_->setCatalogFunctions(autocomplete_.snapshotCatalog());
                system_autoload_dirs_ = std::move(sys_dirs);
                syncEditorAutoloadDirs();
                last_plugin_count_ = plugins;
                last_internal_count_ = internals;
                updateStatusAvsLabel(plugins, internals);
                endActivity("plugin_scan");
                emit catalogUpdated();
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::requestFilterGraphAsync(int mode) {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->scheduler) {
        return;
    }
    beginActivity("filter_graph", QStringLiteral("Dumping filter graph..."));
    auto sched = tab->scheduler;
    bg_pool_.submit(engine::TaskPriority::Normal, [this, sched = std::move(sched),
                                                   mode](std::stop_token) {
        auto res = sched->dumpFilterGraph(mode);
        QString text = res.has_value()
                           ? QString::fromUtf8(*res)
                           : QStringLiteral("DumpFilterGraph error: %1")
                                 .arg(QString::fromUtf8(res.error().message));
        QMetaObject::invokeMethod(
            this,
            [this, text = std::move(text)]() {
                endActivity("filter_graph");
                diagnostics_->setFilterGraphText(text);
            },
            Qt::QueuedConnection);
    });
}

}  // namespace avsprism::ui
