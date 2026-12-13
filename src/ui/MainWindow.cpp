#include "ui/MainWindow.h"
#include "ui/Win11Dwm.h"
#include "version.h"

#include <QAction>
#include <QApplication>
#include <QFileDialog>
#include <QFont>
#include <QHBoxLayout>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <fstream>
#include <sstream>

namespace avsprism::ui {

namespace {

constexpr const char* kDefaultDemoScript = R"(# AvsPrism — AviSynth+ Demo Script (F5 to reload, Space to play)
ColorBarsHD(width=1280, height=720)
ConvertToYUV420(matrix="Rec709")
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

    tabs_ = new TabManager(avs_lib_, this);
    debounce_timer_ = new QTimer(this);
    debounce_timer_->setSingleShot(true);
    debounce_timer_->setInterval(350);

    buildMenus();
    buildLayout();
    connectSignals();

    if (!avs_lib_) {
        preview_->viewport()->showErrorBanner(QStringLiteral(
            "AviSynth.dll not found. Install 64-bit AviSynth+ or set path in Settings."));
    }

    newTab(QStringLiteral("Demo.avs"), QString::fromUtf8(kDefaultDemoScript));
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
    connect(act_reload, &QAction::triggered, this, &MainWindow::reloadActiveTab);
    connect(act_auto, &QAction::toggled, this, [this](bool on) { auto_reload_ = on; });
    connect(act_quit, &QAction::triggered, this, &QWidget::close);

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
    connect(act_play, &QAction::triggered, this, [this]() { preview_->togglePlayback(); });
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
    editor_ = new QPlainTextEdit(editor_dock_);
    QFont mono(QStringLiteral("Cascadia Code"), 10);
    mono.setStyleHint(QFont::Monospace);
    editor_->setFont(mono);
    editor_->setLineWrapMode(QPlainTextEdit::NoWrap);
    editor_dock_->setWidget(editor_);
    addDockWidget(Qt::LeftDockWidgetArea, editor_dock_);
    resizeDocks({editor_dock_}, {480}, Qt::Horizontal);

    status_avs_ = new QLabel(this);
    status_gpu_ = new QLabel(this);
    status_clip_ = new QLabel(this);
    status_pixel_ = new QLabel(this);
    status_pixel_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Mono', Consolas;"));

    statusBar()->addWidget(status_avs_);
    statusBar()->addWidget(status_gpu_);
    statusBar()->addWidget(status_clip_, 1);
    statusBar()->addPermanentWidget(status_pixel_);

    if (avs_lib_) {
        const auto& c = avs_lib_->capabilities();
        status_avs_->setText(QStringLiteral("AviSynth+ API v%1.%2  |")
                                 .arg(c.interface_version)
                                 .arg(c.interface_bugfix));
    } else {
        status_avs_->setText(QStringLiteral("AviSynth+ Not Loaded  |"));
    }
    if (d3d_device_) {
        status_gpu_->setText(
            QStringLiteral("D3D11: %1  |").arg(QString::fromUtf8(d3d_device_->adapterName())));
    }
}

void MainWindow::connectSignals() {
    connect(tab_bar_, &QTabBar::currentChanged, this, &MainWindow::onActiveTabChanged);
    connect(tab_bar_, &QTabBar::tabCloseRequested, this, &MainWindow::onTabCloseRequested);

    connect(editor_, &QPlainTextEdit::textChanged, this, [this]() {
        if (syncing_editor_) {
            return;
        }
        if (auto* tab = tabs_->activeTab()) {
            tab->script_text = editor_->toPlainText();
            tab->dirty = true;
        }
        if (auto_reload_) {
            debounce_timer_->start();
        }
    });
    connect(debounce_timer_, &QTimer::timeout, this, &MainWindow::reloadActiveTab);
    connect(preview_, &PreviewPane::seekRequested, tabs_, &TabManager::seekActive);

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
            });
    connect(preview_->viewport(), &VideoViewport::pixelHoverLeft, this,
            [this]() { status_pixel_->clear(); });

    connect(tabs_, &TabManager::tabCompiled, this,
            [this](int tab_id, const engine::CompileOutcome& outcome) {
                auto* active = tabs_->activeTab();
                if (active == nullptr || active->id != tab_id) {
                    return;
                }
                preview_->viewport()->clearErrorBanner();
                if (outcome.clip_info.has_value()) {
                    const auto& ci = *outcome.clip_info;
                    preview_->configureClip(ci.num_frames, ci.fps_num, ci.fps_den);
                } else {
                    preview_->viewport()->showErrorBanner(
                        QStringLiteral("Script evaluated to %1 (no video clip)")
                            .arg(QString::fromUtf8(outcome.display_value)));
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
            });

    connect(tabs_, &TabManager::tabFrameReady, this,
            [this](int tab_id, const engine::FrameDelivery& d) {
                if (auto* active = tabs_->activeTab(); active && active->id == tab_id) {
                    preview_->presentPrimaryFrame(d.frame_number, d.frame);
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
    tabs_->setActiveIndex(index);
    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        return;
    }

    syncing_editor_ = true;
    editor_->setPlainText(tab->script_text);
    syncing_editor_ = false;

    if (tab->clip_info.has_value()) {
        const auto& ci = *tab->clip_info;
        preview_->configureClip(ci.num_frames, ci.fps_num, ci.fps_den);
    }
    if (tab->last_error.has_value()) {
        preview_->viewport()->showErrorBanner(QString::fromUtf8(tab->last_error->message));
    } else {
        preview_->viewport()->clearErrorBanner();
    }
    if (tab->scheduler) {
        preview_->setCachedRanges(tab->scheduler->cachedRanges());
    }
    if (tab->last_frame) {
        preview_->viewport()->setPrimaryFrame(tab->last_frame);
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
    const QByteArray utf8 = editor_->toPlainText().toUtf8();
    out.write(utf8.constData(), utf8.size());
    tab->dirty = false;
}

void MainWindow::reloadActiveTab() {
    if (tabs_->activeTab() != nullptr) {
        tabs_->compileTab(tabs_->activeIndex(), editor_->toPlainText());
    }
}

void MainWindow::applyTheme(AppTheme theme) {
    theme_ = theme;
    if (auto* app = qobject_cast<QApplication*>(QApplication::instance())) {
        ThemeManager::apply(*app, theme_);
    }
    applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
    preview_->refreshThemeIcons(ThemeManager::colors(theme_).text_primary);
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
