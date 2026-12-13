#include "ui/MainWindow.h"
#include "avs/AvsEnvironment.h"
#include "avs/PluginCatalog.h"
#include "render/FrameExport.h"
#include "render/GpuScopes.h"
#include "ui/Win11Dwm.h"
#include "ui/panels/CommandPalette.h"
#include "ui/panels/PluginManagerDialog.h"
#include "version.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImage>
#include <QList>

#include <chrono>
#include <cmath>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <fstream>
#include <sstream>

namespace avsprism::ui {

namespace {

constexpr const char* kDefaultDemoScript = R"(# AvsPrism — AviSynth+ Demo Script (F5 to reload, Space to play)
[<separator="Color Grading">]
ColorBarsHD(width=1280, height=720)
ConvertToYUV420(matrix="Rec709")
Tweak(hue=[<"Hue", -180.0, 180.0, 0.0 % 1.0>], sat=[<"Saturation", 0.0, 3.0, 1.00 % 0.05>])
ConvertBits(10)
propSet("_Matrix", 1)
propSet("_ColorRange", 1)
Prefetch(4)
)";

}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("AvsPrism %1").arg(QString::fromUtf8(kVersionString.data())));
    resize(1480, 900);
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks |
                   QMainWindow::AllowTabbedDocks);

    if (auto lib = avs::AvsLibrary::load(); lib.has_value()) {
        avs_lib_ = *lib;
    }
    if (auto dev = render::D3D11Device::create(/*prefer_warp=*/false); dev.has_value()) {
        d3d_device_ = *dev;
    }

    function_docs_.loadCoreDefaults();
    tabs_ = new TabManager(avs_lib_, this);
    debounce_timer_ = new QTimer(this);
    debounce_timer_->setSingleShot(true);
    debounce_timer_->setInterval(350);
    autosave_timer_ = new QTimer(this);
    autosave_timer_->setInterval(30000);

    buildLayout();
    buildMenus();
    connectSignals();

    if (!avs_lib_) {
        preview_->viewport()->showErrorBanner(QStringLiteral(
            "AviSynth.dll not found. Install 64-bit AviSynth+ or set path in Settings."));
    } else {
        rescanPluginCatalogAsync();
    }

    if (!restoreSessionSnapshot()) {
        newTab(QStringLiteral("Demo.avs"), QString::fromUtf8(kDefaultDemoScript));
    }
    autosave_timer_->start();
}

MainWindow::~MainWindow() {
    audio_engine_.stop();
    bg_pool_.shutdown();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    saveSessionSnapshot();
    audio_engine_.stop();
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
    auto* act_new = file_menu->addAction(QStringLiteral("&New Script"), QKeySequence::New);
    auto* act_open = file_menu->addAction(QStringLiteral("&Open Script..."), QKeySequence::Open);
    auto* act_save = file_menu->addAction(QStringLiteral("&Save"), QKeySequence::Save);
    auto* act_save_as = file_menu->addAction(QStringLiteral("Save &As..."), QKeySequence::SaveAs);
    file_menu->addSeparator();
    auto* act_snap = file_menu->addAction(QStringLiteral("Save Frame S&napshot..."),
                                          QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    auto* act_copy_img = file_menu->addAction(QStringLiteral("Copy Frame to &Clipboard"),
                                              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    file_menu->addSeparator();
    auto* act_reload = file_menu->addAction(QStringLiteral("&Reload Preview"), QKeySequence(Qt::Key_F5));
    auto* act_auto = file_menu->addAction(QStringLiteral("Auto-Reload on Edit"));
    act_auto->setCheckable(true);
    file_menu->addSeparator();
    auto* act_quit = file_menu->addAction(QStringLiteral("E&xit"), QKeySequence::Quit);

    connect(act_new, &QAction::triggered, this, [this]() {
        newTab(QStringLiteral("Untitled %1.avs").arg(tabs_->count() + 1),
               QStringLiteral("BlankClip(length=240, width=1280, height=720, pixel_type=\"YV12\")\n"));
    });
    connect(act_open, &QAction::triggered, this, &MainWindow::openFileDialog);
    connect(act_save, &QAction::triggered, this, [this]() { saveActiveTab(false); });
    connect(act_save_as, &QAction::triggered, this, [this]() { saveActiveTab(true); });
    connect(act_snap, &QAction::triggered, this, &MainWindow::saveFrameSnapshotDialog);
    connect(act_copy_img, &QAction::triggered, this, &MainWindow::copyFrameToClipboard);
    connect(act_reload, &QAction::triggered, this, &MainWindow::reloadActiveTab);
    connect(act_auto, &QAction::toggled, this, [this](bool on) { auto_reload_ = on; });
    connect(act_quit, &QAction::triggered, this, &QWidget::close);

    auto* edit_menu = menuBar()->addMenu(QStringLiteral("&Edit"));
    auto* act_find = edit_menu->addAction(QStringLiteral("&Find..."), QKeySequence::Find);
    auto* act_replace = edit_menu->addAction(QStringLiteral("&Replace..."), QKeySequence::Replace);
    auto* act_comment = edit_menu->addAction(QStringLiteral("Toggle Line &Comment"),
                                             QKeySequence(Qt::CTRL | Qt::Key_Slash));
    auto* act_complete = edit_menu->addAction(QStringLiteral("Trigger &Autocomplete"),
                                              QKeySequence(Qt::CTRL | Qt::Key_Space));
    connect(act_find, &QAction::triggered, this, [this]() { editor_->openFindBar(false); });
    connect(act_replace, &QAction::triggered, this, [this]() { editor_->openFindBar(true); });
    connect(act_comment, &QAction::triggered, this, [this]() { editor_->toggleComment(); });
    connect(act_complete, &QAction::triggered, this, [this]() { editor_->triggerCompletion(); });

    auto* play_menu = menuBar()->addMenu(QStringLiteral("&Playback"));
    auto* act_play =
        play_menu->addAction(QStringLiteral("Play / Pause"), QKeySequence(Qt::CTRL | Qt::Key_P));
    auto* act_prev = play_menu->addAction(QStringLiteral("Previous Frame"),
                                          QKeySequence(Qt::ALT | Qt::Key_Left));
    auto* act_next =
        play_menu->addAction(QStringLiteral("Next Frame"), QKeySequence(Qt::ALT | Qt::Key_Right));
    auto* act_prev_s = play_menu->addAction(QStringLiteral("Back 1 Second"),
                                            QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_Left));
    auto* act_next_s = play_menu->addAction(QStringLiteral("Forward 1 Second"),
                                            QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_Right));
    play_menu->addSeparator();
    auto* act_bm_tog = play_menu->addAction(QStringLiteral("Toggle Bookmark"),
                                            QKeySequence(Qt::CTRL | Qt::Key_B));
    auto* act_bm_next =
        play_menu->addAction(QStringLiteral("Next Bookmark"), QKeySequence(Qt::Key_F2));
    auto* act_bm_prev = play_menu->addAction(QStringLiteral("Previous Bookmark"),
                                             QKeySequence(Qt::SHIFT | Qt::Key_F2));
    connect(act_play, &QAction::triggered, this, [this]() { preview_->togglePlayback(); });
    connect(act_bm_tog, &QAction::triggered, crop_trim_, &CropTrimPanel::toggleBookmarkAtCurrent);
    connect(act_bm_next, &QAction::triggered, crop_trim_, &CropTrimPanel::jumpNextBookmark);
    connect(act_bm_prev, &QAction::triggered, crop_trim_, &CropTrimPanel::jumpPrevBookmark);
    connect(act_prev, &QAction::triggered, this, [this]() { preview_->stepFrames(-1); });
    connect(act_next, &QAction::triggered, this, [this]() { preview_->stepFrames(1); });
    connect(act_prev_s, &QAction::triggered, this, [this]() {
        preview_->stepFrames(-std::max(1, static_cast<int>(preview_->playback().nominalFps())));
    });
    connect(act_next_s, &QAction::triggered, this, [this]() {
        preview_->stepFrames(std::max(1, static_cast<int>(preview_->playback().nominalFps())));
    });

    auto* view_menu = menuBar()->addMenu(QStringLiteral("&View"));
    auto* act_fit =
        view_menu->addAction(QStringLiteral("Fit to Window"), QKeySequence(Qt::CTRL | Qt::Key_1));
    auto* act_100 =
        view_menu->addAction(QStringLiteral("Zoom 100%"), QKeySequence(Qt::CTRL | Qt::Key_0));
    auto* act_grid = view_menu->addAction(QStringLiteral("Pixel Grid (>= 800%)"));
    act_grid->setCheckable(true);
    act_grid->setChecked(true);
    auto* act_alpha = view_menu->addAction(QStringLiteral("Alpha Checkerboard"));
    act_alpha->setCheckable(true);
    view_menu->addSeparator();
    view_menu->addAction(editor_dock_->toggleViewAction());
    view_menu->addAction(diagnostics_dock_->toggleViewAction());
    view_menu->addAction(macro_dock_->toggleViewAction());
    view_menu->addAction(slider_dock_->toggleViewAction());
    view_menu->addAction(inspector_dock_->toggleViewAction());
    view_menu->addAction(scope_dock_->toggleViewAction());
    view_menu->addAction(crop_trim_dock_->toggleViewAction());
    view_menu->addSeparator();
    auto* act_theme = view_menu->addAction(QStringLiteral("Toggle Dark / Light Theme"));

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
    });

    auto* cmp_menu = menuBar()->addMenu(QStringLiteral("&Compare"));
    auto* act_pin = cmp_menu->addAction(QStringLiteral("Pin Active Tab as Compare B"));
    auto* act_clr = cmp_menu->addAction(QStringLiteral("Clear Compare B"));
    connect(act_pin, &QAction::triggered, this, [this]() {
        tabs_->setCompareIndex(tabs_->activeIndex());
        if (auto* cmp = tabs_->compareTab(); cmp && cmp->last_frame) {
            preview_->presentCompareFrame(cmp->last_frame);
        }
    });
    connect(act_clr, &QAction::triggered, this, [this]() {
        tabs_->setCompareIndex(-1);
        preview_->clearCompareFrame();
    });

    auto* tools_menu = menuBar()->addMenu(QStringLiteral("&Tools"));
    auto* act_palette = tools_menu->addAction(QStringLiteral("&Command Palette..."),
                                              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
    tools_menu->addSeparator();
    auto* act_plugins = tools_menu->addAction(QStringLiteral("&Plugin && Function Catalog..."));
    auto* act_rescan = tools_menu->addAction(QStringLiteral("&Rescan AviSynth+ Plugins"));
    auto* act_graph = tools_menu->addAction(QStringLiteral("Dump &Filter Graph"));
    connect(act_palette, &QAction::triggered, this, &MainWindow::openCommandPalette);
    connect(act_plugins, &QAction::triggered, this, &MainWindow::openPluginManagerDialog);
    connect(act_rescan, &QAction::triggered, this, &MainWindow::rescanPluginCatalogAsync);
    connect(act_graph, &QAction::triggered, this, [this]() {
        diagnostics_dock_->show();
        requestFilterGraphAsync(0);
    });
}

void MainWindow::buildLayout() {
    auto* central = new QWidget(this);
    auto* root_lay = new QVBoxLayout(central);
    root_lay->setContentsMargins(0, 0, 0, 0);
    root_lay->setSpacing(0);

    auto* tab_row = new QWidget(central);
    auto* tab_lay = new QHBoxLayout(tab_row);
    tab_lay->setContentsMargins(6, 4, 6, 0);
    tab_lay->setSpacing(4);

    tab_bar_ = new QTabBar(tab_row);
    tab_bar_->setTabsClosable(true);
    tab_bar_->setMovable(false);
    tab_bar_->setExpanding(false);

    auto* btn_add = new QToolButton(tab_row);
    btn_add->setText(QStringLiteral("+"));
    btn_add->setToolTip(QStringLiteral("New Script Tab (Ctrl+N)"));
    connect(btn_add, &QToolButton::clicked, this, [this]() {
        newTab(QStringLiteral("Untitled %1.avs").arg(tabs_->count() + 1),
               QStringLiteral("BlankClip(length=240, width=1280, height=720, pixel_type=\"YV12\")\n"));
    });

    tab_lay->addWidget(tab_bar_, 1);
    tab_lay->addWidget(btn_add);

    preview_ = new PreviewPane(d3d_device_, central);
    root_lay->addWidget(tab_row);
    root_lay->addWidget(preview_, 1);
    setCentralWidget(central);

    editor_dock_ = new QDockWidget(QStringLiteral("Script Editor"), this);
    editor_dock_->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea |
                                  Qt::BottomDockWidgetArea);
    editor_ = new EditorPane(editor_dock_);
    editor_->setAutocompleteEngine(&autocomplete_);
    editor_->setFunctionDocs(&function_docs_);
    editor_->applyTheme(theme_);
    editor_dock_->setWidget(editor_);
    addDockWidget(Qt::LeftDockWidgetArea, editor_dock_);
    resizeDocks({editor_dock_}, {500}, Qt::Horizontal);

    diagnostics_dock_ = new QDockWidget(QStringLiteral("Diagnostics & Filter Graph"), this);
    diagnostics_dock_->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::RightDockWidgetArea |
                                       Qt::LeftDockWidgetArea);
    diagnostics_ = new DiagnosticsPanel(diagnostics_dock_);
    diagnostics_dock_->setWidget(diagnostics_);
    addDockWidget(Qt::BottomDockWidgetArea, diagnostics_dock_);

    macro_dock_ = new QDockWidget(QStringLiteral("Macros & CLI Encoder"), this);
    macro_panel_ = new MacroPanel(macro_dock_);
    macro_dock_->setWidget(macro_panel_);
    addDockWidget(Qt::BottomDockWidgetArea, macro_dock_);
    tabifyDockWidget(diagnostics_dock_, macro_dock_);
    diagnostics_dock_->raise();
    resizeDocks({diagnostics_dock_}, {140}, Qt::Vertical);

    slider_dock_ = new QDockWidget(QStringLiteral("Sliders"), this);
    slider_panel_ = new SliderPanel(slider_dock_);
    slider_panel_->setCatalogSource(&autocomplete_, &function_docs_);
    slider_dock_->setWidget(slider_panel_);

    inspector_dock_ = new QDockWidget(QStringLiteral("Inspector"), this);
    inspector_ = new InspectorPanel(inspector_dock_);
    inspector_dock_->setWidget(inspector_);

    scope_dock_ = new QDockWidget(QStringLiteral("GPU Scopes"), this);
    scope_panel_ = new ScopePanel(d3d_device_, scope_dock_);
    scope_dock_->setWidget(scope_panel_);

    crop_trim_dock_ = new QDockWidget(QStringLiteral("Crop / Trim / Bookmarks"), this);
    crop_trim_ = new CropTrimPanel(crop_trim_dock_);
    crop_trim_dock_->setWidget(crop_trim_);

    addDockWidget(Qt::RightDockWidgetArea, slider_dock_);
    tabifyDockWidget(slider_dock_, inspector_dock_);
    tabifyDockWidget(inspector_dock_, scope_dock_);
    tabifyDockWidget(scope_dock_, crop_trim_dock_);
    slider_dock_->raise();
    resizeDocks({slider_dock_}, {310}, Qt::Horizontal);

    status_avs_ = new QLabel(this);
    status_gpu_ = new QLabel(this);
    status_clip_ = new QLabel(this);
    status_cursor_ = new QLabel(QStringLiteral("Ln 1, Col 1  |"), this);
    status_pixel_ = new QLabel(this);
    status_pixel_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Mono', Consolas;"));

    statusBar()->addWidget(status_avs_);
    statusBar()->addWidget(status_gpu_);
    statusBar()->addWidget(status_clip_, 1);
    statusBar()->addPermanentWidget(status_cursor_);
    statusBar()->addPermanentWidget(status_pixel_);

    updateStatusAvsLabel(0, 0);
    if (d3d_device_) {
        status_gpu_->setText(
            QStringLiteral("D3D11: %1  |").arg(QString::fromUtf8(d3d_device_->adapterName())));
    }
}

void MainWindow::connectSignals() {
    connect(tab_bar_, &QTabBar::currentChanged, this, &MainWindow::onActiveTabChanged);
    connect(tab_bar_, &QTabBar::tabCloseRequested, this, &MainWindow::onTabCloseRequested);

    connect(editor_, &EditorPane::textChanged, this, [this]() {
        if (syncing_editor_) {
            return;
        }
        if (auto* tab = tabs_->activeTab()) {
            tab->script_text = editor_->text();
            tab->dirty = true;
            slider_panel_->syncFromScript(tab->script_text);
        }
        if (auto_reload_) {
            debounce_timer_->start();
        }
    });
    connect(slider_panel_, &SliderPanel::scriptUpdated, this,
            [this](const QString& updated, bool compile_now) {
                syncing_editor_ = true;
                editor_->setText(updated);
                syncing_editor_ = false;
                if (auto* tab = tabs_->activeTab()) {
                    tab->script_text = updated;
                    tab->dirty = true;
                }
                if (compile_now) {
                    reloadActiveTab();
                }
            });
    connect(slider_panel_, &SliderPanel::insertSnippetRequested, this, [this](const QString& snip) {
        editor_->insertTextAtCursor(snip);
        slider_panel_->syncFromScript(editor_->text(), true);
    });
    connect(scope_panel_, &ScopePanel::applyAutocropRequested, this,
            [this](const render::AutocropRect& rect) {
                crop_trim_->applyAutocropRect(rect);
                editor_->insertTextAtCursor(QString::fromStdString(rect.formatAvsCrop()) +
                                            QLatin1Char('\n'));
            });
    connect(crop_trim_, &CropTrimPanel::insertSnippetRequested, editor_,
            &EditorPane::insertTextAtCursor);
    connect(crop_trim_, &CropTrimPanel::seekRequested, tabs_, &TabManager::seekActive);
    connect(crop_trim_, &CropTrimPanel::gpuAutocropRequested, this, &MainWindow::runGpuAutocrop);
    connect(crop_trim_, &CropTrimPanel::timelineMarkersChanged, this,
            [this](const std::vector<int>& bookmarks, const std::vector<engine::TrimRange>& trims) {
                preview_->timeline()->setBookmarks(bookmarks);
                preview_->timeline()->setTrimRanges(trims);
            });
    connect(editor_, &EditorPane::appShortcutRequested, this, [this](EditorAppShortcut sc) {
        if (sc == EditorAppShortcut::Reload) {
            reloadActiveTab();
        } else if (sc == EditorAppShortcut::Save) {
            saveActiveTab(false);
        }
    });
    connect(editor_, &EditorPane::cursorPositionChanged, this, [this](int line, int col) {
        status_cursor_->setText(QStringLiteral("Ln %1, Col %2  |").arg(line).arg(col));
    });
    connect(diagnostics_, &DiagnosticsPanel::errorActivated, editor_, &EditorPane::gotoLineColumn);
    connect(diagnostics_, &DiagnosticsPanel::filterGraphRequested, this,
            &MainWindow::requestFilterGraphAsync);
    connect(debounce_timer_, &QTimer::timeout, this, &MainWindow::reloadActiveTab);
    connect(autosave_timer_, &QTimer::timeout, this, &MainWindow::saveSessionSnapshot);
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
        .set_text = [this](const std::string& s) { editor_->setText(QString::fromUtf8(s)); },
        .insert_text = [this](const std::string& s) { editor_->insertTextAtCursor(QString::fromUtf8(s)); },
        .get_frame = [this]() { return preview_->timeline()->currentFrame(); },
        .seek = [this](int f) { tabs_->seekActive(f); },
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
                    return;
                }
                const char* labels = (fmt.family == avs::ColorFamily::Rgb) ? "RGBA" : "YUVA";
                QString txt = QStringLiteral("(%1, %2)  ").arg(x).arg(y);
                for (int i = 0; i < s.component_count; ++i) {
                    if (s.is_float) {
                        txt += QStringLiteral("%1:%2 ")
                                   .arg(QLatin1Char(labels[i]))
                                   .arg(s.float_values[static_cast<std::size_t>(i)], 0, 'f', 4);
                    } else {
                        txt += QStringLiteral("%1:%2 ")
                                   .arg(QLatin1Char(labels[i]))
                                   .arg(s.int_values[static_cast<std::size_t>(i)]);
                    }
                }
                status_pixel_->setText(txt);
                inspector_->setPixelProbe(x, y, s, fmt);
            });
    connect(preview_->viewport(), &VideoViewport::pixelHoverLeft, this, [this]() {
        status_pixel_->clear();
        inspector_->clearPixelProbe();
    });

    connect(tabs_, &TabManager::tabCompiled, this,
            [this](int tab_id, const engine::CompileOutcome& outcome) {
                if (!outcome.discovered_plugins.empty()) {
                    autocomplete_.mergeSignatures(outcome.discovered_plugins);
                    editor_->setCatalogFunctions(autocomplete_.snapshotCatalog());
                }
                auto* active = tabs_->activeTab();
                if (active == nullptr || active->id != tab_id) {
                    return;
                }
                preview_->viewport()->clearErrorBanner();
                editor_->clearErrorSquiggle();
                if (outcome.clip_info.has_value()) {
                    diagnostics_->clearDiagnostics();
                    const auto& ci = *outcome.clip_info;
                    preview_->configureClip(ci.num_frames, ci.fps_num, ci.fps_den);
                    inspector_->setClipInfo(outcome.clip_info);
                    crop_trim_->setFrameContext(ci.width, ci.height, ci.num_frames, ci.fps());
                } else {
                    const QString info = QStringLiteral("Script evaluated to %1 (no video clip)")
                                             .arg(QString::fromUtf8(outcome.display_value));
                    preview_->viewport()->showErrorBanner(info);
                    diagnostics_->setInfoMessage(info);
                    inspector_->setClipInfo(std::nullopt);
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
                QString msg = QString::fromUtf8(err.message);
                if (err.line > 0) {
                    msg = QStringLiteral("Line %1: %2").arg(err.line).arg(msg);
                }
                preview_->viewport()->showErrorBanner(msg);
                editor_->setErrorSquiggle(err.line, err.column, msg);
                diagnostics_->setScriptError(err);
            });

    connect(tabs_, &TabManager::tabFrameReady, this,
            [this](int tab_id, const engine::FrameDelivery& d) {
                if (auto* active = tabs_->activeTab(); active && active->id == tab_id) {
                    preview_->presentPrimaryFrame(d.frame_number, d.frame);
                    inspector_->setFrame(d.frame);
                    scope_panel_->updateFrame(d.frame,
                                              preview_->viewport()->viewportState().colorimetry);
                    crop_trim_->setCurrentFrame(d.frame_number);
                    updateTelemetryDisplay();
                }
                if (auto* cmp = tabs_->compareTab(); cmp && cmp->id == tab_id) {
                    preview_->presentCompareFrame(d.frame);
                }
            });

    connect(tabs_, &TabManager::tabFrameError, this,
            [this](int tab_id, int frame, const avs::ScriptError& err) {
                if (auto* active = tabs_->activeTab(); active && active->id == tab_id) {
                    preview_->viewport()->showErrorBanner(
                        QStringLiteral("Frame %1 error: %2")
                            .arg(frame)
                            .arg(QString::fromUtf8(err.message)));
                    diagnostics_->setScriptError(err);
                }
            });

    connect(tabs_, &TabManager::tabCacheUpdated, this, [this](int tab_id) {
        if (auto* active = tabs_->activeTab(); active && active->id == tab_id && active->scheduler) {
            preview_->setCachedRanges(active->scheduler->cachedRanges());
            updateTelemetryDisplay();
        }
    });
}

void MainWindow::newTab(const QString& title, const QString& script,
                        const std::filesystem::path& path) {
    const int idx = tabs_->createTab(title, script, path);
    {
        const QSignalBlocker b(tab_bar_);
        tab_bar_->addTab(title);
        tab_bar_->setCurrentIndex(idx);
    }
    onActiveTabChanged(idx);
    tabs_->compileTab(idx, script);
}

void MainWindow::openScriptFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const auto u8_name = path.filename().u8string();
    const QString title = QString::fromUtf8(reinterpret_cast<const char*>(u8_name.data()),
                                            static_cast<qsizetype>(u8_name.size()));
    newTab(title, QString::fromUtf8(ss.str()), path);
}

void MainWindow::onActiveTabChanged(int index) {
    if (index < 0 || index >= tabs_->count()) {
        return;
    }
    const int prev_frame = tabs_->activeTab() ? tabs_->activeTab()->current_frame : 0;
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
    editor_->setScriptDirectory(tab->file_path.empty() ? std::filesystem::path{}
                                                       : tab->file_path.parent_path());
    editor_->setText(tab->script_text);
    slider_panel_->syncFromScript(tab->script_text, true);
    syncing_editor_ = false;

    if (tab->clip_info.has_value()) {
        const auto& ci = *tab->clip_info;
        preview_->configureClip(ci.num_frames, ci.fps_num, ci.fps_den);
        inspector_->setClipInfo(tab->clip_info);
        crop_trim_->setFrameContext(ci.width, ci.height, ci.num_frames, ci.fps());
    } else {
        inspector_->setClipInfo(std::nullopt);
    }
    if (tab->last_error.has_value()) {
        const QString msg = QString::fromUtf8(tab->last_error->message);
        preview_->viewport()->showErrorBanner(msg);
        editor_->setErrorSquiggle(tab->last_error->line, tab->last_error->column, msg);
        diagnostics_->setScriptError(*tab->last_error);
    } else {
        preview_->viewport()->clearErrorBanner();
        editor_->clearErrorSquiggle();
        diagnostics_->clearDiagnostics();
    }
    if (tab->scheduler) {
        preview_->setCachedRanges(tab->scheduler->cachedRanges());
    }
    if (tab->last_frame) {
        preview_->viewport()->setPrimaryFrame(tab->last_frame);
        inspector_->setFrame(tab->last_frame);
        scope_panel_->updateFrame(tab->last_frame,
                                  preview_->viewport()->viewportState().colorimetry);
    }
    tabs_->seekActive(prev_frame);
    updateStatusClipInfo();
    updateTelemetryDisplay();
}

void MainWindow::onTabCloseRequested(int index) {
    if (tabs_->count() <= 1) {
        return;
    }
    tabs_->closeTab(index);
    tab_bar_->removeTab(index);
    onActiveTabChanged(tab_bar_->currentIndex());
}

void MainWindow::openFileDialog() {
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open AviSynth Script"), QString(),
        QStringLiteral("AviSynth Scripts (*.avs *.avsi);;All Files (*)"));
    if (!file.isEmpty()) {
        const QByteArray u8 = file.toUtf8();
        openScriptFile(std::filesystem::path(
            std::u8string(reinterpret_cast<const char8_t*>(u8.constData()), u8.size())));
    }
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

    std::ofstream out(tab->file_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        QMessageBox::warning(this, QStringLiteral("Save Failed"),
                             QStringLiteral("Could not write script file."));
        return;
    }
    const QByteArray utf8 = editor_->text().toUtf8();
    out.write(utf8.constData(), utf8.size());
    tab->dirty = false;
    editor_->setScriptDirectory(tab->file_path.parent_path());
}

void MainWindow::reloadActiveTab() {
    if (tabs_->activeTab() != nullptr) {
        tabs_->compileTab(tabs_->activeIndex(), editor_->text());
    }
}

void MainWindow::applyTheme(AppTheme theme) {
    theme_ = theme;
    if (auto* app = qobject_cast<QApplication*>(QApplication::instance())) {
        ThemeManager::apply(*app, theme_);
    }
    applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
    preview_->refreshThemeIcons(ThemeManager::colors(theme_).text_primary);
    editor_->applyTheme(theme_);
}

void MainWindow::rescanPluginCatalogAsync() {
    if (!avs_lib_) {
        return;
    }
    auto lib = avs_lib_;
    auto dirs = tabs_->autoloadDirs();
    bg_pool_.submit(engine::TaskPriority::Low, [this, lib = std::move(lib),
                                                dirs = std::move(dirs)](std::stop_token) {
        auto env_res = avs::AvsEnvironment::create(lib);
        if (!env_res.has_value()) {
            return;
        }
        for (const auto& d : dirs) {
            (void)(*env_res)->addAutoloadDir(d);
        }
        avs::PluginCatalog catalog;
        catalog.populateFromEnvironment(**env_res);
        const std::size_t plugins = catalog.pluginCount();
        const std::size_t internals = catalog.internalCount();

        QMetaObject::invokeMethod(
            this,
            [this, catalog = std::move(catalog), plugins, internals]() mutable {
                autocomplete_.setCatalog(std::move(catalog));
                editor_->setCatalogFunctions(autocomplete_.snapshotCatalog());
                updateStatusAvsLabel(plugins, internals);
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
            [this, text = std::move(text)]() { diagnostics_->setFilterGraphText(text); },
            Qt::QueuedConnection);
    });
}

void MainWindow::openPluginManagerDialog() {
    PluginManagerDialog dlg(theme_, this);
    dlg.setCatalog(autocomplete_.snapshotCatalog(), &function_docs_);

    connect(&dlg, &PluginManagerDialog::insertFunctionRequested, this,
            [this](const QString& fn) {
                editor_->insertTextAtCursor(fn + QStringLiteral("()"));
                editor_->focusEditor();
            });
    connect(&dlg, &PluginManagerDialog::autoloadDirAdded, this,
            [this, &dlg](const std::filesystem::path& dir) {
                tabs_->addAutoloadDir(dir);
                dlg.setStatusNote(QStringLiteral("Added autoload directory — rescanning..."));
                rescanPluginCatalogAsync();
            });
    connect(&dlg, &PluginManagerDialog::filterDbImportRequested, this,
            [this, &dlg](const std::filesystem::path& file) {
                const std::size_t n = function_docs_.importAvsPmodFile(file);
                dlg.setStatusNote(
                    QStringLiteral("Imported %1 filter definitions from AvsPmod database").arg(n));
                dlg.setCatalog(autocomplete_.snapshotCatalog(), &function_docs_);
            });
    connect(this, &MainWindow::catalogUpdated, &dlg, [this, &dlg]() {
        dlg.setCatalog(autocomplete_.snapshotCatalog(), &function_docs_);
    });
    connect(&dlg, &PluginManagerDialog::rescanRequested, this, [this, &dlg]() {
        dlg.setStatusNote(QStringLiteral("Rescanning AviSynth+ plugins..."));
        rescanPluginCatalogAsync();
    });
    dlg.exec();
}

void MainWindow::saveFrameSnapshotDialog() {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->last_frame || !d3d_device_) {
        return;
    }
    const QString def_name = QStringLiteral("frame_%1.png").arg(tab->current_frame);
    const QString file = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Frame Snapshot"), def_name,
        QStringLiteral("PNG Image (*.png);;TIFF Image (*.tiff *.tif);;BMP Image (*.bmp);;JPEG Image (*.jpg)"));
    if (file.isEmpty()) {
        return;
    }

    auto rendered = render::renderFrameToRgba8(d3d_device_, *tab->last_frame,
                                               preview_->viewport()->viewportState().colorimetry);
    if (!rendered.has_value()) {
        QMessageBox::warning(this, QStringLiteral("Snapshot Failed"),
                             QString::fromUtf8(rendered.error()));
        return;
    }
    const std::filesystem::path out_path(file.toStdWString());
    bg_pool_.submit(engine::TaskPriority::Normal,
                    [this, img = std::move(*rendered), out_path](std::stop_token) {
                        auto res = render::exportRgba8ToFile(img.rgba8, img.width, img.height,
                                                             out_path);
                        if (!res.has_value()) {
                            QMetaObject::invokeMethod(
                                this,
                                [this, msg = QString::fromUtf8(res.error())]() {
                                    QMessageBox::warning(this, QStringLiteral("Snapshot Failed"),
                                                         msg);
                                },
                                Qt::QueuedConnection);
                        }
                    });
}

void MainWindow::copyFrameToClipboard() {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->last_frame || !d3d_device_) {
        return;
    }
    auto rendered = render::renderFrameToRgba8(d3d_device_, *tab->last_frame,
                                               preview_->viewport()->viewportState().colorimetry);
    if (!rendered.has_value()) {
        return;
    }
    QImage qimg(rendered->rgba8.data(), rendered->width, rendered->height, rendered->width * 4,
                QImage::Format_RGBA8888);
    if (auto* cb = QApplication::clipboard()) {
        cb->setImage(qimg.copy());
    }
}

void MainWindow::runGpuAutocrop(int mod_align) {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->last_frame || !d3d_device_) {
        return;
    }
    render::GpuScopes scopes(d3d_device_);
    auto crop = scopes.detectAutocrop(*tab->last_frame, mod_align, 0.06f,
                                      preview_->viewport()->viewportState().colorimetry);
    if (crop.has_value() && crop->valid) {
        crop_trim_->applyAutocropRect(*crop);
    }
}

void MainWindow::openCommandPalette() {
    QList<QAction*> all;
    for (QAction* top : menuBar()->actions()) {
        if (auto* menu = top->menu()) {
            all.append(menu->actions());
        }
    }
    CommandPalette dlg(all, theme_, this);
    dlg.exec();
}

void MainWindow::syncAudioPlayback(bool playing) {
    if (!playing) {
        audio_engine_.stop();
        preview_->playback().setClockSource(nullptr);
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->scheduler || !tab->clip_info.has_value() ||
        !tab->clip_info->has_audio || tab->clip_info->audio_sample_rate <= 0) {
        return;
    }
    const auto& ci = *tab->clip_info;
    engine::AudioStreamSpec spec{
        .sample_rate = ci.audio_sample_rate,
        .channels = ci.audio_channels,
        .avs_sample_type = ci.audio_sample_type,
        .total_samples = ci.num_audio_samples,
    };
    const double start_sec = preview_->playback().frameToSeconds(preview_->timeline()->currentFrame());
    const auto start_sample = static_cast<std::int64_t>(std::llround(start_sec * ci.audio_sample_rate));
    auto sched = tab->scheduler;

    auto res = audio_engine_.start(
        spec, start_sample,
        [sched = std::move(sched)](void* dst, std::int64_t pos, std::int64_t count) {
            return sched->readAudio(dst, pos, count).has_value();
        });
    if (res.has_value()) {
        preview_->playback().setClockSource([this]() {
            const double ac = audio_engine_.playbackClockSeconds();
            if (ac >= 0.0) {
                return ac;
            }
            using namespace std::chrono;
            return duration<double>(steady_clock::now().time_since_epoch()).count();
        });
    }
}

void MainWindow::saveSessionSnapshot() {
    engine::SessionSnapshot snap;
    snap.dark_theme = (theme_ == AppTheme::Dark);
    snap.active_tab_index = std::max(0, tabs_->activeIndex());
    snap.autoload_dirs = tabs_->autoloadDirs();
    for (int i = 0; i < tabs_->count(); ++i) {
        if (const auto* t = tabs_->tabAt(i)) {
            const QByteArray tu8 = t->title.toUtf8();
            const QByteArray su8 = t->script_text.toUtf8();
            snap.tabs.push_back(engine::SavedTabState{
                .title = std::string(tu8.constData(), static_cast<std::size_t>(tu8.size())),
                .file_path = t->file_path,
                .script_text = std::string(su8.constData(), static_cast<std::size_t>(su8.size())),
                .current_frame = t->current_frame,
                .dirty = t->dirty,
            });
        }
    }
    (void)engine::SessionStore::save(engine::SessionStore::defaultSessionPath(), snap);
}

bool MainWindow::restoreSessionSnapshot() {
    auto loaded = engine::SessionStore::load(engine::SessionStore::defaultSessionPath());
    if (!loaded.has_value() || loaded->tabs.empty()) {
        return false;
    }
    for (const auto& d : loaded->autoload_dirs) {
        tabs_->addAutoloadDir(d);
    }
    if (!loaded->dark_theme) {
        applyTheme(AppTheme::Light);
    }
    for (const auto& st : loaded->tabs) {
        const int idx =
            tabs_->createTab(QString::fromUtf8(st.title), QString::fromUtf8(st.script_text), st.file_path);
        if (auto* tab = tabs_->tabAt(idx)) {
            tab->current_frame = st.current_frame;
            tab->dirty = st.dirty;
        }
        const QSignalBlocker b(tab_bar_);
        tab_bar_->addTab(QString::fromUtf8(st.title));
        tabs_->compileTab(idx, QString::fromUtf8(st.script_text));
    }
    const int target_idx = std::clamp(loaded->active_tab_index, 0, tabs_->count() - 1);
    {
        const QSignalBlocker b(tab_bar_);
        tab_bar_->setCurrentIndex(target_idx);
    }
    onActiveTabChanged(target_idx);
    return true;
}

void MainWindow::updateStatusAvsLabel(std::size_t plugins, std::size_t internals) {
    if (!avs_lib_) {
        status_avs_->setText(QStringLiteral("AviSynth+ Not Loaded  |"));
        return;
    }
    const auto& c = avs_lib_->capabilities();
    if (plugins > 0 || internals > 0) {
        status_avs_->setText(QStringLiteral("AviSynth+ v%1.%2 (%3 plugins, %4 internal)  |")
                                 .arg(c.interface_version)
                                 .arg(c.interface_bugfix)
                                 .arg(plugins)
                                 .arg(internals));
    } else {
        status_avs_->setText(QStringLiteral("AviSynth+ API v%1.%2  |")
                                 .arg(c.interface_version)
                                 .arg(c.interface_bugfix));
    }
}

void MainWindow::updateStatusClipInfo() {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->clip_info.has_value()) {
        status_clip_->setText(QStringLiteral("No active clip"));
        return;
    }
    const auto& ci = *tab->clip_info;
    const QString hdr =
        preview_->viewport()->isHdrOutputActive() ? QStringLiteral(" • HDR10") : QString();
    status_clip_->setText(
        QStringLiteral("%1×%2 • %3 • %4 fps • %5 frames%6")
            .arg(ci.width)
            .arg(ci.height)
            .arg(QString::fromUtf8(ci.format.name.data(),
                                   static_cast<qsizetype>(ci.format.name.size())))
            .arg(ci.fps(), 0, 'f', 3)
            .arg(ci.num_frames)
            .arg(hdr));
}

void MainWindow::updateTelemetryDisplay() {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->scheduler) {
        return;
    }
    const auto tel = tab->scheduler->telemetry();
    const double mb = static_cast<double>(tel.cache_stats.used_bytes) / (1024.0 * 1024.0);
    preview_->setTelemetryText(QStringLiteral("%1 fps • %2 ms • %3 MB")
                                   .arg(preview_->playback().measuredFps(), 0, 'f', 1)
                                   .arg(tel.avg_decode_ms, 0, 'f', 1)
                                   .arg(mb, 0, 'f', 1));
}

}  // namespace avsprism::ui
