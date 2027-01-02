#include "ui/MainWindow.h"
#include "ui/panels/SettingsDialog.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QTabBar>
#include <QTest>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>

#ifdef _WIN32
#include <Scintilla.h>
#include <dwmapi.h>
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

void raiseWidget(QWidget* w, int x = 60, int y = 40) {
    if (w == nullptr) return;
    w->move(x, y);
#ifdef _WIN32
    if (auto* hwnd = reinterpret_cast<HWND>(w->winId())) {
        ShowWindow(hwnd, SW_RESTORE);
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
    }
#endif
    QTest::qWait(80);
}

void captureShot(QWidget* w, const QString& filename) {
    const QString dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
    if (dir.isEmpty() || w == nullptr) return;
    QDir().mkpath(dir);
    QCursor::setPos(0, 0);
    QToolTip::hideText();
    QApplication::processEvents();
    QTest::qWait(140);

    QRect rc = w->frameGeometry();
#ifdef _WIN32
    if (auto* hwnd = reinterpret_cast<HWND>(w->winId())) {
        RECT dwm_rc{};
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, 9, &dwm_rc, sizeof(dwm_rc)))) {
            const double dpr = std::max(1.0, w->devicePixelRatioF());
            rc = QRect(static_cast<int>(dwm_rc.left / dpr), static_cast<int>(dwm_rc.top / dpr),
                       static_cast<int>((dwm_rc.right - dwm_rc.left) / dpr),
                       static_cast<int>((dwm_rc.bottom - dwm_rc.top) / dpr));
        }
    }
#endif
    if (QScreen* scr = QGuiApplication::primaryScreen()) {
        const QPixmap pm = scr->grabWindow(0, rc.x(), rc.y(), rc.width(), rc.height());
        (void)pm.save(dir + QLatin1Char('/') + filename, "PNG");
    }
}

void clearTopMost(QWidget* w) {
#ifdef _WIN32
    if (w != nullptr) {
        if (auto* hwnd = reinterpret_cast<HWND>(w->winId())) {
            SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        }
    }
#else
    (void)w;
#endif
}

}  // namespace

class UiSettingsTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QApplication::setWindowIcon(ThemeManager::makeAppIcon());
        ThemeManager::apply(*qApp, AppTheme::Dark);
    }

    void allSixSettingsPagesDarkAndLight() {
        engine::AppSettings init;
        init.paths.autoload_dirs = {L"C:\\AviSynth\\CustomPlugins"};
        SettingsDialog dlg(init, AppTheme::Dark, SettingsPage::Video);
        dlg.show();
        raiseWidget(&dlg, 100, 60);

        struct PageCase {
            SettingsPage page;
            const char* slug;
        };
        const PageCase pages[] = {
            {SettingsPage::Video, "01_video"},
            {SettingsPage::Editor, "02_editor"},
            {SettingsPage::Autocomplete, "03_autocomplete"},
            {SettingsPage::Sliders, "04_sliders"},
            {SettingsPage::Paths, "05_paths"},
            {SettingsPage::Updates, "06_updates"},
        };

        // Dark theme pass: zero horizontal overflow on every page
        for (const auto& pc : pages) {
            dlg.selectPage(pc.page);
            QTest::qWait(60);
            for (auto* sa : dlg.findChildren<QScrollArea*>()) {
                if (sa->isVisible()) {
                    QVERIFY2(!sa->horizontalScrollBar()->isVisible(),
                             "Settings page should not clip horizontally");
                }
            }
            captureShot(&dlg, QStringLiteral("settings_%1_dark.png").arg(QString::fromLatin1(pc.slug)));
        }

        // Live Dark -> Light transition inside open SettingsDialog
        ThemeManager::apply(*qApp, AppTheme::Light);
        dlg.applyTheme(AppTheme::Light);
        QTest::qWait(80);
        for (const auto& pc : pages) {
            dlg.selectPage(pc.page);
            QTest::qWait(60);
            captureShot(&dlg, QStringLiteral("settings_%1_light.png").arg(QString::fromLatin1(pc.slug)));
        }

        // Toggle the refresh-on-preview-click checkbox and verify Restore Defaults resets everything
        QCOMPARE(dlg.currentSettings().paths.autoload_dirs.size(), std::size_t{1});
        QCOMPARE(dlg.currentSettings().video.refresh_on_preview_click, true);
        dlg.selectPage(SettingsPage::Video);
        QCheckBox* click_refresh_cb = nullptr;
        for (auto* cb : dlg.findChildren<QCheckBox*>()) {
            if (cb->text().contains(QStringLiteral("clicking video"), Qt::CaseInsensitive)) {
                click_refresh_cb = cb;
                break;
            }
        }
        QVERIFY(click_refresh_cb != nullptr);
        QVERIFY(click_refresh_cb->isChecked());
        click_refresh_cb->setChecked(false);
        QCOMPARE(dlg.currentSettings().video.refresh_on_preview_click, false);

        dlg.selectPage(SettingsPage::Paths);
        QCOMPARE(dlg.currentSettings().paths.plugin_isolation,
                 engine::PluginIsolationMode::InProcess);
        QCOMPARE(dlg.currentSettings().paths.auto_respawn_worker, true);
        for (auto* cb : dlg.findChildren<QComboBox*>()) {
            if (cb->isVisible()) {
                const int oop_idx =
                    cb->findData(static_cast<int>(engine::PluginIsolationMode::OutOfProcess));
                if (oop_idx >= 0) {
                    cb->setCurrentIndex(oop_idx);
                    break;
                }
            }
        }
        QCOMPARE(dlg.currentSettings().paths.plugin_isolation,
                 engine::PluginIsolationMode::OutOfProcess);

        dlg.resetToDefaults();
        QVERIFY(dlg.currentSettings().paths.autoload_dirs.empty());
        QCOMPARE(dlg.currentSettings().paths.plugin_isolation,
                 engine::PluginIsolationMode::InProcess);
        QCOMPARE(dlg.currentSettings().paths.auto_respawn_worker, true);
        QCOMPARE(dlg.currentSettings().video.refresh_on_preview_click, true);
        QVERIFY(click_refresh_cb->isChecked());
        QCOMPARE(dlg.currentSettings().video.frame_cache_mb, 512);
        QCOMPARE(dlg.currentSettings().editor.dark_theme, true);

        clearTopMost(&dlg);
        dlg.close();
        ThemeManager::apply(*qApp, AppTheme::Dark);
    }

    void timelineDragAndViewportWheelSettings() {
        // 1. TimelineWidget: live update while dragging vs release-only seek
        TimelineWidget tl;
        tl.resize(400, 34);
        tl.setTotalFrames(100);
        tl.show();
        QTest::qWait(40);

        QSignalSpy seek_spy(&tl, &TimelineWidget::seekRequested);
        tl.setUpdateWhileDragging(true);
        QTest::mousePress(&tl, Qt::LeftButton, Qt::NoModifier, QPoint(100, 17));
        QTest::mouseMove(&tl, QPoint(220, 17));
        QTest::mouseRelease(&tl, Qt::LeftButton, Qt::NoModifier, QPoint(220, 17));
        QVERIFY2(seek_spy.count() >= 2, "Live drag should emit seek during press and move");

        seek_spy.clear();
        tl.setUpdateWhileDragging(false);
        QTest::mousePress(&tl, Qt::LeftButton, Qt::NoModifier, QPoint(80, 17));
        QTest::mouseMove(&tl, QPoint(260, 17));
        QCOMPARE(seek_spy.count(), 0);
        QTest::mouseRelease(&tl, Qt::LeftButton, Qt::NoModifier, QPoint(260, 17));
        QCOMPARE(seek_spy.count(), 1);
        tl.close();

        // 2. VideoViewport: WheelFunction Zoom vs FrameStep vs FrameStepCtrlZoom
        auto dev = render::D3D11Device::create(/*prefer_warp=*/true);
        VideoViewport vp(dev.has_value() ? *dev : nullptr);
        vp.resize(400, 240);
        vp.show();
        QTest::qWait(60);

        auto* canvas = vp.findChildren<QWidget*>().last();
        QVERIFY(canvas != nullptr);
        QSignalSpy zoom_spy(&vp, &VideoViewport::zoomChanged);
        QSignalSpy step_spy(&vp, &VideoViewport::wheelStepRequested);

        auto sendWheel = [&](int y_delta, Qt::KeyboardModifiers mods) {
            QWheelEvent ev(QPointF(100, 100), canvas->mapToGlobal(QPointF(100, 100)), QPoint(),
                           QPoint(0, y_delta), Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QApplication::sendEvent(canvas, &ev);
        };

        vp.setWheelFunction(engine::WheelFunction::Zoom);
        sendWheel(120, Qt::NoModifier);
        QCOMPARE(zoom_spy.count(), 1);
        QCOMPARE(step_spy.count(), 0);

        zoom_spy.clear();
        vp.setWheelFunction(engine::WheelFunction::FrameStep);
        sendWheel(120, Qt::NoModifier);
        sendWheel(-120, Qt::NoModifier);
        QCOMPARE(zoom_spy.count(), 0);
        QCOMPARE(step_spy.count(), 2);
        QCOMPARE(step_spy.at(0).at(0).toInt(), 1);
        QCOMPARE(step_spy.at(1).at(0).toInt(), -1);

        step_spy.clear();
        vp.setWheelFunction(engine::WheelFunction::FrameStepCtrlZoom);
        sendWheel(120, Qt::NoModifier);
        QCOMPARE(step_spy.count(), 1);
        QCOMPARE(zoom_spy.count(), 0);
        sendWheel(120, Qt::ControlModifier);
        QCOMPARE(zoom_spy.count(), 1);
        vp.close();
    }

    void sharedTimelineFocusRefreshEditorAndQuickSave() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);

        // 1. Apply EditorSettings and verify live Scintilla state
        auto s = win.settings();
        s.editor.tab_width = 2;
        s.editor.indent_with_spaces = false;
        s.editor.word_wrap = true;
        s.editor.show_line_numbers = false;
        s.editor.show_whitespace = true;
        s.video.frame_cache_mb = 256;
        s.video.prefetch_ahead = 4;
        s.video.prefetch_behind = 1;
        win.applySettings(s, /*persist=*/false);

#ifdef _WIN32
        auto* sci = static_cast<HWND>(win.editorPane()->editor()->nativeScintillaHwnd());
        QVERIFY(sci != nullptr);
        QCOMPARE(static_cast<int>(SendMessageW(sci, SCI_GETTABWIDTH, 0, 0)), 2);
        QCOMPARE(static_cast<int>(SendMessageW(sci, SCI_GETUSETABS, 0, 0)), 1);
        QCOMPARE(static_cast<int>(SendMessageW(sci, SCI_GETWRAPMODE, 0, 0)), SC_WRAP_WORD);
        QCOMPARE(static_cast<int>(SendMessageW(sci, SCI_GETMARGINWIDTHN, 0, 0)), 0);
        QCOMPARE(static_cast<int>(SendMessageW(sci, SCI_GETVIEWWS, 0, 0)), SCWS_VISIBLEALWAYS);
#endif
        QCOMPARE(win.tabManager()->activeTab()->cache->stats().max_bytes,
                 std::size_t{256} * 1024ULL * 1024ULL);

        // Restore clean editor defaults
        s.editor = engine::EditorSettings{};
        win.applySettings(s, /*persist=*/false);
#ifdef _WIN32
        QVERIFY(static_cast<int>(SendMessageW(sci, SCI_GETMARGINWIDTHN, 0, 0)) > 0);
        QCOMPARE(static_cast<int>(SendMessageW(sci, SCI_GETWRAPMODE, 0, 0)), SC_WRAP_NONE);
#endif

        // 2. Shared timeline (same characteristics vs mismatched characteristics vs disabled)
        win.previewPane()->jumpToFrame(24);
        QTRY_COMPARE_WITH_TIMEOUT(win.tabManager()->activeTab()->current_frame, 24, 5000);

        // Open a 2nd tab with matching clip length/fps via Ctrl+N then compile identical ColorBarsHD
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_N, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(win.tabManager()->count(), 2, 3000);
        // Tab 1 has BlankClip(length=240, 24fps) — different characteristics from ColorBarsHD!
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value(), 6000);
        // Switch back to Tab 0 (frame 24), then to Tab 1 (different chars -> stays at 0)
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageUp, Qt::ControlModifier);
        QTest::qWait(80);
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageDown, Qt::ControlModifier);
        QTest::qWait(120);
        QCOMPARE(win.tabManager()->activeIndex(), 1);
        QCOMPARE(win.tabManager()->activeTab()->current_frame, 0);

        // Switch back to Tab 0 first while same_chars_only is still true (keeps Tab 0 at 24),
        // then allow shared timeline across differing clips -> switching to Tab 1 carries 24 over!
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageUp, Qt::ControlModifier);
        QTest::qWait(80);
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QCOMPARE(win.tabManager()->activeTab()->current_frame, 24);

        s.video.shared_timeline = true;
        s.video.shared_timeline_same_chars_only = false;
        win.applySettings(s, /*persist=*/false);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageDown, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(win.tabManager()->activeTab()->current_frame, 24, 5000);

        // Disable shared timeline -> seeking Tab 1 to 40 and switching to Tab 0 leaves Tab 0 at 24
        s.video.shared_timeline = false;
        win.applySettings(s, /*persist=*/false);
        win.previewPane()->jumpToFrame(40);
        QTRY_COMPARE_WITH_TIMEOUT(win.tabManager()->activeTab()->current_frame, 40, 5000);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageUp, Qt::ControlModifier);
        QTest::qWait(100);
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QCOMPARE(win.tabManager()->activeTab()->current_frame, 24);

        // Switch back to Tab 1 and close it
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageDown, Qt::ControlModifier);
        QTest::qWait(80);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(win.tabManager()->count(), 1, 3000);

        // 3. Focus preview upon refresh (F5)
        s.video.focus_preview_on_refresh = true;
        win.applySettings(s, /*persist=*/false);
        win.editorPane()->focusEditor();
        QTest::qWait(60);
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(win.previewPane()->viewport()->hasPreviewFocus(), 5000);

        // 4. Sliders + Toggle Checkboxes + Radio Buttons visual & interactive check
        const QString slider_script = QStringLiteral(
            "[<separator=\"Tone & Mode\">]\n"
            "ColorBarsHD(width=1280, height=720)\n"
            "Tweak(hue=[<\"Hue\", -180.0, 180.0, 15.0 % 1.0>])\n"
            "[<Sharpen=1>]\nSharpen(0.2)\n[</Sharpen>]\n"
            "[<Preset/Rec709=1>]\nConvertToYUV420(matrix=\"Rec709\")\n[</Preset>]\n"
            "[<Preset/Rec601=0>]\nConvertToYUV420(matrix=\"Rec601\")\n[</Preset>]\n");
        win.editorPane()->setText(slider_script);
        win.sliderPanel()->syncFromScript(slider_script, true);
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->last_frame != nullptr, 6000);
        win.toolDrawer()->openPage(0);
        captureShot(&win, QStringLiteral("drawer_sliders_toggles_radios.png"));

        // 5. Quick Save PNG honoring settings.paths.quick_save_dir
        const auto tmp_dir = std::filesystem::temp_directory_path() / "avsprism_quicksave_test";
        std::filesystem::remove_all(tmp_dir);
        s.paths.quick_save_dir = tmp_dir;
        win.applySettings(s, /*persist=*/false);

        auto ctx_menu = win.buildVideoContextMenu();
        QAction* qsave_act = nullptr;
        for (QAction* a : ctx_menu->actions()) {
            if (a->text().contains(QStringLiteral("Quick Save PNG"))) {
                qsave_act = a;
                break;
            }
        }
        QVERIFY(qsave_act != nullptr);
        qsave_act->trigger();

        std::filesystem::path saved_png;
        QTRY_VERIFY_WITH_TIMEOUT(
            ([&]() {
                if (!std::filesystem::exists(tmp_dir)) return false;
                for (const auto& entry : std::filesystem::directory_iterator(tmp_dir)) {
                    if (entry.path().extension() == ".png" && entry.file_size() > 64) {
                        saved_png = entry.path();
                        return true;
                    }
                }
                return false;
            }()),
            5000);
        {
            std::ifstream f(saved_png, std::ios::binary);
            unsigned char sig[4]{};
            f.read(reinterpret_cast<char*>(sig), 4);
            QCOMPARE(sig[0], static_cast<unsigned char>(0x89));
            QCOMPARE(sig[1], static_cast<unsigned char>('P'));
            QCOMPARE(sig[2], static_cast<unsigned char>('N'));
            QCOMPARE(sig[3], static_cast<unsigned char>('G'));
        }
        std::filesystem::remove_all(tmp_dir);

        clearTopMost(&win);
        win.close();
    }

    void viewportPanRestrictionWhenFrameFits() {
        auto dev = render::D3D11Device::create(/*prefer_warp=*/true);
        VideoViewport vp(dev.has_value() ? *dev : nullptr);
        vp.resize(600, 400);
        vp.show();
        QTest::qWait(60);

        auto* canvas = vp.findChildren<QWidget*>().last();
        QVERIFY(canvas != nullptr);
        const double dpr = canvas->devicePixelRatioF();
        const int phys_w = std::max(1, static_cast<int>(std::lround(canvas->width() * dpr)));
        const int phys_h = std::max(1, static_cast<int>(std::lround(canvas->height() * dpr)));

        const auto fmt = avs::describePixelFormat(AVS_CS_RGBP);
        auto small_frame = avs::FrameBuffer::allocate(0, 320, 240, fmt);
        QVERIFY(small_frame != nullptr);
        vp.setPrimaryFrame(small_frame);

        auto dragCanvas = [&](Qt::MouseButton btn = Qt::LeftButton) {
            QTest::mousePress(canvas, btn, Qt::NoModifier, QPoint(150, 150));
            QTest::mouseMove(canvas, QPoint(260, 230));
            const auto cursor_during = canvas->cursor().shape();
            QTest::mouseRelease(canvas, btn, Qt::NoModifier, QPoint(260, 230));
            return cursor_during;
        };

        // 1. Fit mode: whole frame fits -> left & middle drag must NOT pan or show closed-hand
        vp.setFitToWindow();
        QVERIFY(!vp.canPan());
        QVERIFY(dragCanvas(Qt::LeftButton) != Qt::ClosedHandCursor);
        QCOMPARE(vp.viewportState().pan_x, 0.0f);
        QCOMPARE(vp.viewportState().pan_y, 0.0f);
        QVERIFY(dragCanvas(Qt::MiddleButton) != Qt::ClosedHandCursor);
        QCOMPARE(vp.viewportState().pan_x, 0.0f);
        QCOMPARE(vp.viewportState().pan_y, 0.0f);

        // 2. 100% zoom where 320x240 fits completely inside viewport -> must NOT pan
        vp.setZoomPercent(100.0);
        QVERIFY(!vp.canPan());
        QVERIFY(dragCanvas(Qt::LeftButton) != Qt::ClosedHandCursor);
        QCOMPARE(vp.viewportState().pan_x, 0.0f);
        QCOMPARE(vp.viewportState().pan_y, 0.0f);

        // 3. Zoomed in past viewport on both axes (DPI-safe) -> panning works cleanly on both axes
        const double overflow_zoom =
            std::max(400.0, std::ceil(std::max(phys_w / 320.0, phys_h / 240.0) * 2.5) * 100.0);
        vp.setZoomPercent(overflow_zoom);
        QVERIFY(vp.canPan());
        QCOMPARE(dragCanvas(Qt::LeftButton), Qt::ClosedHandCursor);
        QVERIFY(std::abs(vp.viewportState().pan_x) > 0.01f);
        QVERIFY(std::abs(vp.viewportState().pan_y) > 0.01f);

        // 4. Zooming back out to 100% where whole frame fits -> auto-resets pan to (0, 0)
        vp.setZoomPercent(100.0);
        QVERIFY(!vp.canPan());
        QCOMPARE(vp.viewportState().pan_x, 0.0f);
        QCOMPARE(vp.viewportState().pan_y, 0.0f);

        // 5. Single-axis overflow (DPI-safe): X overflows, Y fits -> X pans, Y strictly locked
        const int wide_w = std::max(500, (phys_w / 2) + 200);
        const int wide_h = std::max(64, phys_h / 4);
        auto wide_frame = avs::FrameBuffer::allocate(1, wide_w, wide_h, fmt);
        vp.setPrimaryFrame(wide_frame);
        vp.setZoomPercent(200.0);
        QVERIFY(vp.canPan());
        QCOMPARE(dragCanvas(Qt::LeftButton), Qt::ClosedHandCursor);
        QVERIFY(std::abs(vp.viewportState().pan_x) > 0.01f);
        QCOMPARE(vp.viewportState().pan_y, 0.0f);

        // 6. Resizing viewport larger so wide_frame fits at 100% -> auto-resets pan to (0, 0)
        vp.setZoomPercent(100.0);
        vp.resize(std::max(600, static_cast<int>(std::ceil((wide_w + 100) / dpr))), 400);
        QTest::qWait(40);
        QVERIFY(!vp.canPan());
        QCOMPARE(vp.viewportState().pan_x, 0.0f);
        QCOMPARE(vp.viewportState().pan_y, 0.0f);

        vp.close();
    }

    void refreshOnPreviewClickBehavior() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);
        QCOMPARE(win.settings().video.refresh_on_preview_click, true);
        QCOMPARE(win.tabManager()->activeTab()->script_modified_since_compile, false);

        auto* canvas = win.previewPane()->viewport()->findChildren<QWidget*>().last();
        QVERIFY(canvas != nullptr);

        // 1. Clicking video preview when script is NOT modified must not trigger redundant compile
        QSignalSpy compiled_spy(win.tabManager(), &TabManager::tabCompiled);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(120, 100));
        QTest::qWait(250);
        QCOMPARE(compiled_spy.count(), 0);

        // 2. Edit script via Scintilla replaceByteRange -> click preview -> auto-refreshes!
        const std::string cur = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(
            0, cur.size(), "BlankClip(length=60, width=640, height=360, pixel_type=\"YV12\")\n");
        QVERIFY(win.tabManager()->activeTab()->script_modified_since_compile);

        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(120, 100));
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1, 5000);
        QCOMPARE(win.tabManager()->activeTab()->clip_info->width, 640);
        QCOMPARE(win.tabManager()->activeTab()->clip_info->height, 360);
        QCOMPARE(win.tabManager()->activeTab()->script_modified_since_compile, false);

        // 3. Disable refresh_on_preview_click in Settings -> edit -> click preview does NOT compile
        auto s = win.settings();
        s.video.refresh_on_preview_click = false;
        win.applySettings(s, /*persist=*/false);
        compiled_spy.clear();

        const std::string cur2 = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(
            0, cur2.size(), "BlankClip(length=60, width=320, height=180, pixel_type=\"YV12\")\n");
        QVERIFY(win.tabManager()->activeTab()->script_modified_since_compile);

        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(120, 100));
        QTest::qWait(300);
        QCOMPARE(compiled_spy.count(), 0);
        QCOMPARE(win.tabManager()->activeTab()->clip_info->width, 640);

        // Manual F5 / reload still compiles cleanly
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1, 5000);
        QCOMPARE(win.tabManager()->activeTab()->clip_info->width, 320);
        QCOMPARE(win.tabManager()->activeTab()->clip_info->height, 180);

        // 4. Multi-tab isolation: Tab 0 modified, switch to clean Tab 1 -> click preview does NOT
        //    compile Tab 1; switch back to Tab 0 -> click preview auto-compiles Tab 0!
        s.video.refresh_on_preview_click = true;
        win.applySettings(s, /*persist=*/false);
        const std::string cur3 = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(
            0, cur3.size(), "BlankClip(length=60, width=480, height=270, pixel_type=\"YV12\")\n");
        QVERIFY(win.tabManager()->activeTab()->script_modified_since_compile);

        const auto orig_cwd = std::filesystem::current_path();
        const auto tmp_dir =
            std::filesystem::temp_directory_path() / "avsprism_click_refresh_tab_test";
        std::filesystem::create_directories(tmp_dir);
        const auto tmp_avs = tmp_dir / "CleanTab.avs";
        {
            std::ofstream out(tmp_avs);
            out << "BlankClip(length=60, width=800, height=450, pixel_type=\"YV12\")\n";
        }
        win.openScriptFile(tmp_avs);
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeIndex() == 1 &&
                                     win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 800,
                                 5000);
        compiled_spy.clear();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(120, 100));
        QTest::qWait(250);
        QCOMPARE(compiled_spy.count(), 0);

        auto* tab_bar = win.findChild<QTabBar*>();
        QVERIFY(tab_bar != nullptr);
        tab_bar->setCurrentIndex(0);
        QTest::qWait(60);
        QVERIFY(win.tabManager()->activeTab()->script_modified_since_compile);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(120, 100));
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1, 5000);
        QCOMPARE(win.tabManager()->activeTab()->clip_info->width, 480);
        QCOMPARE(win.tabManager()->activeTab()->clip_info->height, 270);
        QCOMPARE(win.tabManager()->activeTab()->script_modified_since_compile, false);

        clearTopMost(&win);
        win.close();
        std::error_code ec;
        std::filesystem::current_path(orig_cwd, ec);
        std::filesystem::remove_all(tmp_dir, ec);
    }

    void emptyStateCloseLastTabAndBlankScript() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);
        QVERIFY(!win.isEmptyState());
        QCOMPARE(win.tabManager()->count(), 1);

        // 1. Blank/whitespace-only script in an open tab clears frame WITHOUT red error banner
        QSignalSpy compiled_spy(win.tabManager(), &TabManager::tabCompiled);
        const std::string cur = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(0, cur.size(), "   \n");
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1, 5000);
        QVERIFY(!win.previewPane()->viewport()->isErrorBannerVisible());
        QVERIFY(win.tabManager()->activeTab()->last_frame == nullptr);
        QCOMPARE(win.previewPane()->timeline()->totalFrames(), 0);
        captureShot(&win, QStringLiteral("blank_script_clean.png"));

        // 2. Non-empty void script (e.g. assignment without clip) shows banner WITHOUT Go to Error
        compiled_spy.clear();
        const std::string cur_blank = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(0, cur_blank.size(), "x = 42\n");
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1, 5000);
        QVERIFY(win.previewPane()->viewport()->isErrorBannerVisible());
        QVERIFY(!win.previewPane()->viewport()->isErrorJumpButtonVisible());

        // 3. Ctrl+W on the last tab closes it and enters the polished Empty State
        QTest::keyClick(&win, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(win.isEmptyState(), 2000);
        QCOMPARE(win.tabManager()->count(), 0);
        QCOMPARE(win.tabManager()->activeIndex(), -1);
        QVERIFY(win.emptyStateWidget()->isVisible());
        QTest::qWait(80);
        captureShot(&win, QStringLiteral("empty_state_dark.png"));

        // Live Dark -> Light theme switch while in Empty State
        win.applyTheme(AppTheme::Light);
        QTest::qWait(80);
        captureShot(&win, QStringLiteral("empty_state_light.png"));
        win.applyTheme(AppTheme::Dark);
        QTest::qWait(60);

        // 4. Repeated Ctrl+W & tab-dependent actions while empty are safe no-ops
        QTest::keyClick(&win, Qt::Key_W, Qt::ControlModifier);
        win.triggerReload();
        win.toggleFocus();
        QTest::qWait(60);
        QVERIFY(win.isEmptyState());
        QCOMPARE(win.tabManager()->count(), 0);

        // 5. Clicking "New Script" CTA exits Empty State and compiles a fresh tab
        auto* btn_new = win.emptyStateWidget()->findChild<QPushButton*>(
            QStringLiteral("EmptyNewScriptBtn"));
        QVERIFY(btn_new != nullptr);
        QTest::mouseClick(btn_new, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!win.isEmptyState() && win.tabManager()->count() == 1 &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 6000);

        // 6. Clicking the tab's X close button also closes the last tab back to Empty State
        auto* tab_bar = win.findChild<QTabBar*>();
        QVERIFY(tab_bar != nullptr);
        auto* close_btn = qobject_cast<QToolButton*>(tab_bar->tabButton(0, QTabBar::RightSide));
        QVERIFY(close_btn != nullptr);
        QTest::mouseClick(close_btn, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(win.isEmptyState(), 2000);
        QCOMPARE(win.tabManager()->count(), 0);

        // 7. Ctrl+N from Empty State opens a new tab cleanly
        QTest::keyClick(win.emptyStateWidget(), Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(!win.isEmptyState() && win.tabManager()->count() == 1, 3000);

        // 8. Close again and verify drag-and-drop of a .avs script onto MainWindow opens it
        QTest::keyClick(&win, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(win.isEmptyState(), 2000);

        const auto orig_cwd = std::filesystem::current_path();
        const auto tmp_dir = std::filesystem::temp_directory_path() / "avsprism_drop_empty_test";
        std::filesystem::create_directories(tmp_dir);
        const auto drop_avs = tmp_dir / "Dropped.avs";
        {
            std::ofstream out(drop_avs);
            out << "BlankClip(length=30, width=320, height=240, pixel_type=\"YV12\")\n";
        }
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(QString::fromStdWString(drop_avs.wstring()))});
        QDragEnterEvent enter_ev(QPoint(200, 200), Qt::CopyAction, &mime, Qt::LeftButton,
                                 Qt::NoModifier);
        QApplication::sendEvent(&win, &enter_ev);
        QVERIFY(enter_ev.isAccepted());

        QDropEvent drop_ev(QPointF(200, 200), Qt::CopyAction, &mime, Qt::LeftButton,
                           Qt::NoModifier);
        QApplication::sendEvent(&win, &drop_ev);
        QVERIFY(drop_ev.isAccepted());
        QVERIFY(!win.isEmptyState());
        QCOMPARE(win.tabManager()->count(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 320,
                                 10000);

        clearTopMost(&win);
        win.close();
        std::error_code ec;
        std::filesystem::current_path(orig_cwd, ec);
        std::filesystem::remove_all(tmp_dir, ec);
    }

    void outOfProcessIsolationAndCrashRecoveryUi() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        // Wait for Tab 0 (healthy In-Process Demo.avs)
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);

        // Open Tab 1 and switch it live to Out-of-Process Isolated Worker (AvsPrismWorker.exe)
        QTest::keyClick(&win, Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->count() == 2 &&
                                     win.tabManager()->activeIndex() == 1,
                                 4000);
        win.tabManager()->setTabIsolationMode(1, engine::PluginIsolationMode::OutOfProcess);
        QCOMPARE(win.tabManager()->activeTab()->isolation_mode,
                 engine::PluginIsolationMode::OutOfProcess);
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->last_frame != nullptr &&
                                     win.tabManager()->activeTab()->clip_info.has_value(),
                                 10000);

        // Verify right-click context menu reflects checked per-tab isolation & Restart action
        auto ctx = win.buildVideoContextMenu();
        bool found_iso = false;
        bool found_restart = false;
        for (QAction* a : ctx->actions()) {
            if (a->text().contains(QStringLiteral("Isolate Tab"))) {
                found_iso = true;
                QVERIFY(a->isChecked());
            }
            if (a->text().contains(QStringLiteral("Restart Isolated Worker"))) {
                found_restart = true;
            }
        }
        QVERIFY(found_iso);
        QVERIFY(found_restart);

        // Load fatal-crashing plugin in Tab 1 (frame 0..14 ok beyond prefetch, frame 15 crashes 0xC0000409)
        QSignalSpy crash_spy(win.tabManager(), &TabManager::tabWorkerCrashed);
        std::string plugin_path(AVSPRISM_TEST_CPP_PLUGIN_PATH);
        std::replace(plugin_path.begin(), plugin_path.end(), '\\', '/');
        const std::string crash_script =
            "LoadPlugin(\"" + plugin_path +
            "\")\nBlankClip(length=30, width=640, height=360, pixel_type=\"YV12\")\n"
            "PrismCppHardCrash(crash_frame=15)\n";
        const std::string cur = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(0, cur.size(), crash_script);
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 640 &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 10000);

        // Trigger the fatal worker crash on frame 15 -> Host UI survives & displays Recovery Banner!
        win.previewPane()->jumpToFrame(15);
        QTRY_VERIFY_WITH_TIMEOUT(crash_spy.count() >= 1, 10000);
        QVERIFY(win.tabManager()->activeTab()->worker_crashed);
        QVERIFY(win.tabManager()->activeTab()->worker_auto_respawned);
        QVERIFY(win.previewPane()->viewport()->isErrorBannerVisible());
        QCOMPARE(win.previewPane()->viewport()->errorBannerButtonText(),
                 QStringLiteral("Reload Tab"));
        QTest::qWait(80);
        captureShot(&win, QStringLiteral("worker_crash_recovery.png"));

        // Switch to Tab 0 -> completely unaffected, clean banner, healthy frame
        auto* tab_bar = win.findChild<QTabBar*>();
        QVERIFY(tab_bar != nullptr);
        tab_bar->setCurrentIndex(0);
        QTest::qWait(80);
        QVERIFY(!win.previewPane()->viewport()->isErrorBannerVisible());
        QVERIFY(win.tabManager()->activeTab()->last_frame != nullptr);

        // Switch back to Tab 1 -> recovery banner restored; fix script & reload on respawned worker!
        tab_bar->setCurrentIndex(1);
        QTest::qWait(80);
        QVERIFY(win.previewPane()->viewport()->isErrorBannerVisible());
        QCOMPARE(win.previewPane()->viewport()->errorBannerButtonText(),
                 QStringLiteral("Reload Tab"));

        const std::string bad_text = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(
            0, bad_text.size(), "BlankClip(length=30, width=480, height=270, pixel_type=\"YV12\")\n");
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(!win.tabManager()->activeTab()->worker_crashed &&
                                     !win.previewPane()->viewport()->isErrorBannerVisible() &&
                                     win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 480,
                                 10000);

        clearTopMost(&win);
        win.close();
    }

    void cropEditorFullWorkflowAndScreenshots() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        // Wait for initial clip
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);

        // Load a 1280x720 YV12 clip with exact 80px top and 100px bottom black letterbox bars
        QSignalSpy compiled_spy(win.tabManager(), &TabManager::tabCompiled);
        QSignalSpy frame_spy(win.tabManager(), &TabManager::tabFrameReady);
        const std::string letterbox_script =
            "ColorBarsHD(width=1280, height=540)\n"
            "ConvertToYUV420(matrix=\"Rec709\")\n"
            "AddBorders(0, 80, 0, 100, color=$000000)\n";
        const std::string cur = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(0, cur.size(), letterbox_script);
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1 && frame_spy.count() >= 1 &&
                                     win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 1280 &&
                                     win.tabManager()->activeTab()->clip_info->height == 720,
                                 8000);

        // 1. Verify Video -> Crop Editor... exists in top menu bar & in video context menu
        QAction* menu_crop_act = nullptr;
        for (QAction* top : win.menuBar()->actions()) {
            if (top->menu() && top->text().remove(QLatin1Char('&')) == QStringLiteral("Video")) {
                for (QAction* sub : top->menu()->actions()) {
                    if (sub->text().remove(QLatin1Char('&')).startsWith(QStringLiteral("Crop Editor"))) {
                        menu_crop_act = sub;
                        break;
                    }
                }
            }
        }
        QVERIFY2(menu_crop_act != nullptr, "Menu bar must expose Video -> Crop Editor...");

        auto ctx = win.buildVideoContextMenu();
        bool ctx_has_crop = false;
        for (QAction* a : ctx->actions()) {
            if (a->text().startsWith(QStringLiteral("Crop Editor"))) {
                ctx_has_crop = true;
                break;
            }
        }
        QVERIFY2(ctx_has_crop, "Video right-click menu must expose Crop Editor...");

        // 2. Open floating Crop Editor via Video -> Crop Editor...
        menu_crop_act->trigger();
        QTest::qWait(100);
        auto* dlg = win.cropEditorDialog();
        QVERIFY(dlg != nullptr);
        QVERIFY(dlg->isVisible());
        QVERIFY(!dlg->isModal());
        QVERIFY(win.previewPane()->viewport()->isCropInteractive());
        QVERIFY(win.previewPane()->viewport()->cropOverlay().enabled);

        // 3. Run async multi-frame Auto-crop (mod 4, 6 samples) and verify exact detection
        dlg->setModAlign(4);
        dlg->setSampleCount(6);
        dlg->autocropButton()->click();
        QTRY_VERIFY_WITH_TIMEOUT(!dlg->isAutocropBusy() && dlg->margins().top == 80 &&
                                     dlg->margins().bottom == 100,
                                 10000);
        QCOMPARE(dlg->margins().left, 0);
        QCOMPARE(dlg->margins().top, 80);
        QCOMPARE(dlg->margins().right, 0);
        QCOMPARE(dlg->margins().bottom, 100);
        QCOMPARE(dlg->modAlign(), 4);
        QVERIFY(dlg->readoutLabel()->text().contains(QStringLiteral("Crop(0, 80, 0, -100)")));
        QVERIFY(dlg->readoutLabel()->text().contains(QStringLiteral("1280\u00D7540")));
        QVERIFY(dlg->readoutLabel()->text().contains(QStringLiteral("mod 16\u00D74")));
        QVERIFY2(dlg->readoutLabel()->sizeHint().width() <= dlg->readoutLabel()->width(),
                 "Crop readout label must never clip horizontally");

        // Verify D3D11 overlay mirrors detected margins live
        const auto ov = win.previewPane()->viewport()->cropOverlay();
        QCOMPARE(ov.left, 0);
        QCOMPARE(ov.top, 80);
        QCOMPARE(ov.right, 0);
        QCOMPARE(ov.bottom, 100);

        // Capture live Dark & Light theme screenshots of Crop Editor over letterboxed video
        QTest::qWait(160);
        captureShot(&win, QStringLiteral("crop_editor_dark.png"));

        win.applyTheme(AppTheme::Light);
        QTest::qWait(180);
        captureShot(&win, QStringLiteral("crop_editor_light.png"));

        win.applyTheme(AppTheme::Dark);
        QTest::qWait(120);

        // 4. Verify YV12 alignment warning appears on odd margin WITHOUT shifting crop spinboxes or readout
        QApplication::processEvents();
        const int height_before = dlg->height();
        const QPoint top_pos_before = dlg->topSpin()->mapTo(dlg, QPoint(0, 0));
        const QPoint readout_pos_before = dlg->readoutLabel()->mapTo(dlg, QPoint(0, 0));

        dlg->leftSpin()->setValue(3);
        QApplication::processEvents();
        QVERIFY(dlg->warningLabel()->isVisible());
        QVERIFY2(dlg->warningLabel()->sizeHint().width() <= dlg->warningLabel()->width(),
                 "Warning label must fit cleanly on a single line without clipping");
        QCOMPARE(dlg->height(), height_before);
        QCOMPARE(dlg->topSpin()->mapTo(dlg, QPoint(0, 0)), top_pos_before);
        QCOMPARE(dlg->readoutLabel()->mapTo(dlg, QPoint(0, 0)), readout_pos_before);

        dlg->leftSpin()->setValue(0);
        QApplication::processEvents();
        QVERIFY(!dlg->warningLabel()->isVisible());
        QCOMPARE(dlg->height(), height_before);
        QCOMPARE(dlg->topSpin()->mapTo(dlg, QPoint(0, 0)), top_pos_before);
        QCOMPARE(dlg->readoutLabel()->mapTo(dlg, QPoint(0, 0)), readout_pos_before);

        // Capture zoomed-in (1600%) pixel-grid crop overlay screenshot to verify crisp 1px seam
        {
            auto zst = win.previewPane()->viewport()->viewportState();
            zst.fit_to_window = false;
            zst.zoom = 16.0f;
            zst.pan_x = 0.0f;
            zst.pan_y = 0.5f - (80.0f / 720.0f);  // center around top=80 crop boundary
            zst.show_pixel_grid = true;
            win.previewPane()->viewport()->setViewportState(zst);
            QTest::qWait(140);
            captureShot(&win, QStringLiteral("crop_editor_zoomed_1600.png"));
            win.previewPane()->viewport()->setFitToWindow();
            QTest::qWait(80);
        }

        // 5. Simulate left-button mouse drag on the video canvas near left edge -> updates dialog
        QWidget* canvas = win.previewPane()->viewport()->canvasWidget();
        QVERIFY(canvas != nullptr);
        const QPointF p_start(static_cast<double>(canvas->width()) * 0.20,
                              static_cast<double>(canvas->height()) * 0.50);
        const QPointF p_drag(static_cast<double>(canvas->width()) * 0.30,
                             static_cast<double>(canvas->height()) * 0.50);
        {
            QMouseEvent press(QEvent::MouseButtonPress, p_start, canvas->mapToGlobal(p_start),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QMouseEvent move(QEvent::MouseMove, p_drag, canvas->mapToGlobal(p_drag), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);
            QMouseEvent release(QEvent::MouseButtonRelease, p_drag, canvas->mapToGlobal(p_drag),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);
        }
        QVERIFY(dlg->margins().left > 0);
        QCOMPARE(win.previewPane()->viewport()->cropOverlay().left, dlg->margins().left);

        // 6. Reset button zeroes all 4 margins + overlay
        dlg->resetButton()->click();
        QCOMPARE(dlg->margins(), (engine::CropMargins{0, 0, 0, 0}));
        QCOMPARE(win.previewPane()->viewport()->cropOverlay().left, 0);
        QCOMPARE(win.previewPane()->viewport()->cropOverlay().top, 0);

        // 7. Copy to clipboard mode leaves script unchanged and closes overlay
        dlg->setMargins({0, 80, 0, 100}, /*emit_signal=*/true);
        dlg->setInsertMode(engine::CropInsertMode::CopyToClipboard);
        dlg->applyButton()->click();
        QVERIFY(!dlg->isVisible());
        QVERIFY(!win.previewPane()->viewport()->isCropInteractive());
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Crop(0, 80, 0, -100)"));
        QVERIFY(!win.editorPane()->text().contains(QStringLiteral("Crop(")));

        // 8. AtScriptEnd appends Crop(0, 80, 0, -100) and recompiles clip to 1280x540
        win.openCropEditor();
        QVERIFY(dlg->isVisible());
        QCOMPARE(dlg->margins(), (engine::CropMargins{0, 0, 0, 0}));  // fresh open starts at 0
        dlg->setMargins({0, 80, 0, 100}, /*emit_signal=*/true);
        dlg->setInsertMode(engine::CropInsertMode::AtScriptEnd);
        dlg->applyButton()->click();
        QVERIFY(!dlg->isVisible());
        QVERIFY(!win.previewPane()->viewport()->isCropInteractive());
        QVERIFY(win.editorPane()->text().contains(QStringLiteral("Crop(0, 80, 0, -100)")));
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 1280 &&
                                     win.tabManager()->activeTab()->clip_info->height == 540,
                                 8000);

        // 9. ReplaceExistingOrEnd replaces existing Crop(...) in place without duplicating
        win.openCropEditor();
        dlg->setMargins({16, 40, 16, 40}, /*emit_signal=*/true);
        dlg->setInsertMode(engine::CropInsertMode::ReplaceExistingOrEnd);
        dlg->applyButton()->click();
        const QString after_replace = win.editorPane()->text();
        QCOMPARE(after_replace.count(QStringLiteral("Crop(")), 1);
        QVERIFY(after_replace.contains(QStringLiteral("Crop(16, 40, -16, -40)")));
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 1248 &&
                                     win.tabManager()->activeTab()->clip_info->height == 640,
                                 8000);

        // 10. Closing the last tab into empty state automatically dismisses an open Crop Editor
        win.openCropEditor();
        QVERIFY(dlg->isVisible());
        QTest::keyClick(&win, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(win.isEmptyState(), 4000);
        QVERIFY(!dlg->isVisible());
        QVERIFY(!win.previewPane()->viewport()->isCropInteractive());

        clearTopMost(&win);
        win.close();
    }

    void resizeCalculatorWorkflowAndScreenshots() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);

        // Load a 1920x1080 YV12 script matching the AvsPmod screenshot scenario
        QSignalSpy compiled_spy(win.tabManager(), &TabManager::tabCompiled);
        const std::string src_1080 =
            "ColorBarsHD(width=1920, height=1080)\n"
            "ConvertToYUV420(matrix=\"Rec709\")\n";
        const std::string cur = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(0, cur.size(), src_1080);
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1 &&
                                     win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 1920 &&
                                     win.tabManager()->activeTab()->clip_info->height == 1080,
                                 8000);

        // Verify Tools -> Resize Calculator... exists in top menu & video context menu
        QAction* menu_resize_act = nullptr;
        for (QAction* top : win.menuBar()->actions()) {
            if (top->menu() && top->text().remove(QLatin1Char('&')) == QStringLiteral("Tools")) {
                for (QAction* sub : top->menu()->actions()) {
                    if (sub->text().remove(QLatin1Char('&')).startsWith(QStringLiteral("Resize Calculator"))) {
                        menu_resize_act = sub;
                        break;
                    }
                }
            }
        }
        QVERIFY2(menu_resize_act != nullptr, "Menu bar must expose Tools -> Resize Calculator...");

        auto ctx = win.buildVideoContextMenu();
        bool ctx_has_resize = false;
        for (QAction* a : ctx->actions()) {
            if (a->text().startsWith(QStringLiteral("Resize Calculator"))) {
                ctx_has_resize = true;
                break;
            }
        }
        QVERIFY2(ctx_has_resize, "Video context menu must expose Resize Calculator...");

        // Open Resize Calculator & verify default 1920x1088 (mod16) result & 0.74% AR error
        menu_resize_act->trigger();
        QTest::qWait(100);
        auto* dlg = win.resizeCalculatorDialog();
        QVERIFY(dlg != nullptr);
        QVERIFY(dlg->isVisible());
        QVERIFY(!dlg->isModal());
        QCOMPARE(dlg->inputWidthSpin()->value(), 1920);
        QCOMPARE(dlg->inputHeightSpin()->value(), 1080);
        QCOMPARE(dlg->currentCandidate().width, 1920);
        QCOMPARE(dlg->currentCandidate().height, 1088);
        QVERIFY(dlg->arErrorLabel()->text().contains(QStringLiteral("0.74")));
        QCOMPARE(dlg->formattedCommand(), QStringLiteral("LanczosResize(1920, 1088)"));

        // Capture Dark & Light screenshots
        QTest::qWait(120);
        const QString cap_dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
        if (!cap_dir.isEmpty()) {
            QDir().mkpath(cap_dir);
            (void)dlg->grab().save(cap_dir + QStringLiteral("/resize_calc_dlg_dark.png"), "PNG");
        }
        captureShot(&win, QStringLiteral("resize_calc_dark.png"));
        win.applyTheme(AppTheme::Light);
        QTest::qWait(160);
        captureShot(&win, QStringLiteral("resize_calc_light.png"));
        win.applyTheme(AppTheme::Dark);
        QTest::qWait(100);

        // << and >> jump to resolutions within max search AR error (<= 0.3%)
        dlg->prevButton()->click();
        QVERIFY(dlg->currentCandidate().width < 1920);
        QVERIFY(dlg->currentCandidate().ar_error_pct <= 0.3 + 1e-6);
        const int low_w = dlg->currentCandidate().width;
        dlg->nextButton()->click();
        QVERIFY(dlg->currentCandidate().width > low_w);
        QVERIFY(dlg->currentCandidate().ar_error_pct <= 0.3 + 1e-6);

        // Switch to mod 2x2 + Spline36Resize and resize cleanly to 1280x720
        auto cfg = dlg->config();
        cfg.block_w = 2;
        cfg.block_h = 2;
        cfg.resize_template = "Spline36Resize(%width%, %height%)";
        dlg->setConfig(cfg);

        // Move slider to 1280x720 candidate
        const int lo = dlg->resultSlider()->minimum();
        const int hi = dlg->resultSlider()->maximum();
        int idx_720 = -1;
        for (int i = lo; i <= hi; ++i) {
            dlg->resultSlider()->setValue(i);
            if (dlg->currentCandidate().width == 1280 && dlg->currentCandidate().height == 720) {
                idx_720 = i;
                break;
            }
        }
        QVERIFY(idx_720 >= 0);
        QCOMPARE(dlg->formattedCommand(), QStringLiteral("Spline36Resize(1280, 720)"));

        // Copy to clipboard leaves script untouched
        dlg->setInsertMode(engine::CropInsertMode::CopyToClipboard);
        dlg->applyButton()->click();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Spline36Resize(1280, 720)"));
        QVERIFY(!win.editorPane()->text().contains(QStringLiteral("Spline36Resize")));

        // Apply AtScriptEnd appends Spline36Resize(1280, 720) and recompiles to 1280x720
        win.openResizeCalculator();
        dlg->setConfig(cfg);
        for (int i = dlg->resultSlider()->minimum(); i <= dlg->resultSlider()->maximum(); ++i) {
            dlg->resultSlider()->setValue(i);
            if (dlg->currentCandidate().width == 1280 && dlg->currentCandidate().height == 720) {
                break;
            }
        }
        dlg->setInsertMode(engine::CropInsertMode::AtScriptEnd);
        dlg->applyButton()->click();
        QVERIFY(win.editorPane()->text().contains(QStringLiteral("Spline36Resize(1280, 720)")));
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 1280 &&
                                     win.tabManager()->activeTab()->clip_info->height == 720,
                                 8000);

        // ReplaceExistingOrEnd replaces existing resize in place without duplicating
        win.openResizeCalculator();
        dlg->setConfig(cfg);
        for (int i = dlg->resultSlider()->minimum(); i <= dlg->resultSlider()->maximum(); ++i) {
            dlg->resultSlider()->setValue(i);
            if (dlg->currentCandidate().width == 960 && dlg->currentCandidate().height == 540) {
                break;
            }
        }
        dlg->setInsertMode(engine::CropInsertMode::ReplaceExistingOrEnd);
        dlg->applyButton()->click();
        const QString after_rep = win.editorPane()->text();
        QCOMPARE(after_rep.count(QStringLiteral("Resize(")), 1);
        QVERIFY(after_rep.contains(QStringLiteral("Spline36Resize(960, 540)")));
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->width == 960 &&
                                     win.tabManager()->activeTab()->clip_info->height == 540,
                                 8000);

        clearTopMost(&win);
        win.close();
    }

    void audioTrimHelperWorkflowAndScreenshots() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);

        // Load a 24fps clip with real 48kHz stereo audio (Tone)
        QSignalSpy compiled_spy(win.tabManager(), &TabManager::tabCompiled);
        const std::string av_script =
            "v = ColorBarsHD(width=640, height=360).AssumeFPS(24).Trim(0, 239)\n"
            "a = Tone(length=10.0, frequency=440.0, samplerate=48000, channels=2, level=0.75)\n"
            "AudioDub(v, a)\n";
        const std::string cur = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(0, cur.size(), av_script);
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1 &&
                                     win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->has_audio &&
                                     win.tabManager()->activeTab()->clip_info->num_frames == 240,
                                 8000);

        // Verify Tools -> Audio Trim Helper... exists in top menu & video context menu
        QAction* menu_audio_act = nullptr;
        for (QAction* top : win.menuBar()->actions()) {
            if (top->menu() && top->text().remove(QLatin1Char('&')) == QStringLiteral("Tools")) {
                for (QAction* sub : top->menu()->actions()) {
                    if (sub->text().remove(QLatin1Char('&')).startsWith(QStringLiteral("Audio Trim Helper"))) {
                        menu_audio_act = sub;
                        break;
                    }
                }
            }
        }
        QVERIFY2(menu_audio_act != nullptr, "Menu bar must expose Tools -> Audio Trim Helper...");

        auto ctx = win.buildVideoContextMenu();
        bool ctx_has_audio_trim = false;
        for (QAction* a : ctx->actions()) {
            if (a->text().startsWith(QStringLiteral("Audio Trim Helper"))) {
                ctx_has_audio_trim = true;
                break;
            }
        }
        QVERIFY2(ctx_has_audio_trim, "Video context menu must expose Audio Trim Helper...");

        // Open Audio Trim Helper and jump to frame 48 -> waveform & cut marker follow live
        menu_audio_act->trigger();
        QTest::qWait(120);
        auto* dlg = win.audioTrimDialog();
        QVERIFY(dlg != nullptr);
        QVERIFY(dlg->isVisible());
        QVERIFY(!dlg->isModal());
        QVERIFY(dlg->playLoopButton()->isEnabled());
        QVERIFY(dlg->statusNoteLabel()->text().contains(QStringLiteral("48000 Hz")));

        win.previewPane()->jumpToFrame(48);
        QTRY_VERIFY_WITH_TIMEOUT(dlg->currentLoopWindow().anchor_frame == 48, 4000);
        dlg->setLoopMode(engine::AudioLoopMode::AroundCurrentFrame);
        QCOMPARE(dlg->currentLoopWindow().anchor_frame, 48);
        QVERIFY(dlg->currentLoopWindow().start_frame < 48);
        QVERIFY(dlg->currentLoopWindow().end_frame > 48);

        // Set In at frame 48, jump to 120, Set Out -> Trim(48, 120) (73 frames)
        dlg->setInButton()->click();
        win.previewPane()->jumpToFrame(120);
        QTRY_VERIFY_WITH_TIMEOUT(dlg->currentLoopWindow().anchor_frame == 120, 4000);
        dlg->setOutButton()->click();
        QCOMPARE(dlg->trimStartFrame(), 48);
        QCOMPARE(dlg->trimEndFrame(), 120);
        QVERIFY(dlg->readoutLabel()->text().contains(QStringLiteral("Trim(48, 120)")));
        QVERIFY(dlg->readoutLabel()->text().contains(QStringLiteral("73 frames")));

        // Capture Dark & Light screenshots showing live audio waveform strip
        QTest::qWait(260);
        const QString cap_dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
        if (!cap_dir.isEmpty()) {
            QDir().mkpath(cap_dir);
            (void)dlg->grab().save(cap_dir + QStringLiteral("/audio_trim_dlg_dark.png"), "PNG");
        }
        captureShot(&win, QStringLiteral("audio_trim_dark.png"));
        win.applyTheme(AppTheme::Light);
        QTest::qWait(180);
        if (!cap_dir.isEmpty()) {
            (void)dlg->grab().save(cap_dir + QStringLiteral("/audio_trim_dlg_light.png"), "PNG");
        }
        captureShot(&win, QStringLiteral("audio_trim_light.png"));
        win.applyTheme(AppTheme::Dark);
        QTest::qWait(100);

        // Add to Trim List syncs with BookmarkManager
        dlg->addRangeButton()->click();
        QCOMPARE(win.cropTrimPanel()->bookmarkManager().trimRanges().size(), std::size_t{1});
        QCOMPARE(win.cropTrimPanel()->bookmarkManager().trimRanges()[0].start_frame, 48);
        QCOMPARE(win.cropTrimPanel()->bookmarkManager().trimRanges()[0].end_frame, 120);

        // AudioTrim seconds format readout check
        dlg->setTrimFormat(engine::AudioTrimFormat::AudioTrimSeconds);
        QVERIFY(dlg->formattedTrimCommand().startsWith(QStringLiteral("AudioTrim(")));
        dlg->setTrimFormat(engine::AudioTrimFormat::VideoTrim);

        // Apply Trim(48, 120) at script end -> recompiles clip to 73 frames!
        dlg->setInsertMode(engine::CropInsertMode::AtScriptEnd);
        dlg->applyButton()->click();
        QVERIFY(win.editorPane()->text().contains(QStringLiteral("Trim(48, 120)")));
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->clip_info.has_value() &&
                                     win.tabManager()->activeTab()->clip_info->num_frames == 73,
                                 8000);

        // Empty state automatically closes Audio Trim Helper
        QTest::keyClick(&win, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(win.isEmptyState(), 4000);
        QVERIFY(!dlg->isVisible());

        clearTopMost(&win);
        win.close();
    }

    void snapshotBitDepth8And16BitExportContextMenuAndSettings() {
        // 1. SettingsDialog exposes Snapshot bit depth on Video page & resets cleanly to Auto
        {
            engine::AppSettings init;
            SettingsDialog dlg(init, AppTheme::Dark, SettingsPage::Video);
            dlg.show();
            QTest::qWait(40);
            QCOMPARE(dlg.currentSettings().video.snapshot_bit_depth,
                     engine::SnapshotBitDepth::Auto);

            QComboBox* depth_combo = nullptr;
            for (auto* cb : dlg.findChildren<QComboBox*>()) {
                if (cb->isVisible() &&
                    cb->findText(QStringLiteral("16-bit RGB"), Qt::MatchContains) >= 0) {
                    depth_combo = cb;
                    break;
                }
            }
            QVERIFY(depth_combo != nullptr);
            const int idx16 = depth_combo->findData(static_cast<int>(engine::SnapshotBitDepth::Bit16));
            const int idx8 = depth_combo->findData(static_cast<int>(engine::SnapshotBitDepth::Bit8));
            QVERIFY(idx16 >= 0 && idx8 >= 0);

            depth_combo->setCurrentIndex(idx16);
            QCOMPARE(dlg.currentSettings().video.snapshot_bit_depth,
                     engine::SnapshotBitDepth::Bit16);
            depth_combo->setCurrentIndex(idx8);
            QCOMPARE(dlg.currentSettings().video.snapshot_bit_depth,
                     engine::SnapshotBitDepth::Bit8);

            dlg.resetToDefaults();
            QCOMPARE(dlg.currentSettings().video.snapshot_bit_depth,
                     engine::SnapshotBitDepth::Auto);
            dlg.close();
        }

        // 2. Save Frame Snapshot dialog filter & extension resolution
        {
            const auto c1 = MainWindow::resolveSnapshotSaveChoice(
                L"shot.png", QStringLiteral("PNG Image \u2014 8-bit RGB (*.png)"), true);
            QCOMPARE(c1.format, render::ImageExportFormat::Png);
            QCOMPARE(c1.bit_depth, render::ImageBitDepth::Bit8);

            const auto c2 = MainWindow::resolveSnapshotSaveChoice(
                L"shot.png", QStringLiteral("PNG Image \u2014 16-bit RGB (*.png)"), false);
            QCOMPARE(c2.format, render::ImageExportFormat::Png);
            QCOMPARE(c2.bit_depth, render::ImageBitDepth::Bit16);

            const auto c3 = MainWindow::resolveSnapshotSaveChoice(
                L"shot", QStringLiteral("TIFF Image \u2014 16-bit RGB (*.tiff *.tif)"), false);
            QCOMPARE(c3.path.extension().string(), std::string(".tiff"));
            QCOMPARE(c3.format, render::ImageExportFormat::Tiff);
            QCOMPARE(c3.bit_depth, render::ImageBitDepth::Bit16);

            const auto c4 = MainWindow::resolveSnapshotSaveChoice(
                L"shot", QStringLiteral("TIFF Image \u2014 8-bit RGB (*.tiff *.tif)"), true);
            QCOMPARE(c4.path.extension().string(), std::string(".tiff"));
            QCOMPARE(c4.format, render::ImageExportFormat::Tiff);
            QCOMPARE(c4.bit_depth, render::ImageBitDepth::Bit8);

            const auto c5 = MainWindow::resolveSnapshotSaveChoice(
                L"shot.bmp", QStringLiteral("PNG Image \u2014 16-bit RGB (*.png)"), true);
            QCOMPARE(c5.format, render::ImageExportFormat::Bmp);
            QCOMPARE(c5.bit_depth, render::ImageBitDepth::Bit8);

            const auto c6 = MainWindow::resolveSnapshotSaveChoice(
                L"shot", QStringLiteral("JPEG Image \u2014 8-bit RGB (*.jpg *.jpeg)"), true);
            QCOMPARE(c6.path.extension().string(), std::string(".jpg"));
            QCOMPARE(c6.format, render::ImageExportFormat::Jpeg);
            QCOMPARE(c6.bit_depth, render::ImageBitDepth::Bit8);

            const auto c7 = MainWindow::resolveSnapshotSaveChoice(L"shot.png", QString(), true);
            QCOMPARE(c7.bit_depth, render::ImageBitDepth::Bit16);
        }

        // 3. Live MainWindow: 10-bit Auto -> 16-bit PNG, context menu toggle -> 8-bit PNG,
        //    8-bit clip forced to 16-bit RGB -> 16-bit PNG + TIFF, and settings.ini persistence
        const auto tmp_dir =
            std::filesystem::temp_directory_path() / "avsprism_snapshot_16bit_ui_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir);
        const auto settings_file = tmp_dir / "settings.ini";
        const auto session_file = tmp_dir / "session.json";
        const auto qsave_dir = tmp_dir / "quicksave";

        auto readPngIhdr = [](const std::filesystem::path& p) {
            std::ifstream in(p, std::ios::binary);
            std::array<unsigned char, 26> hdr{};
            in.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
            return hdr;
        };

        auto waitForPng = [&](const std::filesystem::path& dir, std::filesystem::path& out_file) {
            out_file.clear();
            QTRY_VERIFY_WITH_TIMEOUT(
                ([&]() {
                    if (!std::filesystem::exists(dir)) return false;
                    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
                        if (entry.path().extension() == ".png" && entry.file_size() > 64) {
                            out_file = entry.path();
                            return true;
                        }
                    }
                    return false;
                }()),
                5000);
        };

        MainWindowOptions opts;
        opts.enable_session_persistence = true;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;
        opts.settings_path_override = settings_file;
        opts.session_path_override = session_file;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);

        auto s = win.settings();
        s.paths.quick_save_dir = qsave_dir;
        s.video.snapshot_bit_depth = engine::SnapshotBitDepth::Auto;
        win.applySettings(s, /*persist=*/true);

        // Compile a 10-bit clip -> Auto defaults to 16-bit RGB!
        QSignalSpy compiled_spy(win.tabManager(), &TabManager::tabCompiled);
        const std::string cur = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(
            0, cur.size(),
            "BlankClip(length=4, width=32, height=16, pixel_type=\"YUV444P10\")\n"
            "Expr(\"sx 16 < 512 513 ?\", \"512\", \"512\")\n"
            "propSet(\"_ColorRange\", 0)\n");
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1 &&
                                     win.tabManager()->activeTab()->last_frame != nullptr &&
                                     win.tabManager()->activeTab()->last_frame->format.bits_per_component == 10,
                                 8000);

        auto findSubmenuAction = [](QMenu* root, const QString& submenu_title,
                                    const QString& item_prefix) -> QAction* {
            for (QAction* a : root->actions()) {
                if (a->menu() && a->text() == submenu_title) {
                    for (QAction* sub : a->menu()->actions()) {
                        if (sub->text().startsWith(item_prefix)) {
                            return sub;
                        }
                    }
                }
            }
            return nullptr;
        };

        // 3a. Context menu shows Quick Save PNG (16-bit RGB) and Auto checked
        {
            auto ctx = win.buildVideoContextMenu();
            QAction* qsave = nullptr;
            for (QAction* a : ctx->actions()) {
                if (a->text().contains(QStringLiteral("Quick Save PNG"))) {
                    qsave = a;
                    break;
                }
            }
            QVERIFY(qsave != nullptr);
            QVERIFY(qsave->text().contains(QStringLiteral("16-bit RGB")));
            QAction* auto_act =
                findSubmenuAction(ctx.get(), QStringLiteral("Snapshot Bit Depth"),
                                  QStringLiteral("Auto"));
            QVERIFY(auto_act != nullptr && auto_act->isChecked());
            qsave->trigger();
        }
        std::filesystem::path png_auto_10bit;
        waitForPng(qsave_dir, png_auto_10bit);
        const auto hdr_auto = readPngIhdr(png_auto_10bit);
        QCOMPARE(hdr_auto[24], static_cast<unsigned char>(16));
        QCOMPARE(hdr_auto[25], static_cast<unsigned char>(2));

        // 3b. Direct 16-bit TIFF + 8-bit PNG sync export helper
        const auto tif16_path = tmp_dir / "direct_16.tiff";
        const auto png8_direct = tmp_dir / "direct_8.png";
        QVERIFY(win.exportActiveFrameSnapshotSync(tif16_path, render::ImageBitDepth::Bit16,
                                                  render::ImageExportFormat::Tiff)
                    .has_value());
        QVERIFY(win.exportActiveFrameSnapshotSync(png8_direct, render::ImageBitDepth::Bit8,
                                                  render::ImageExportFormat::Png)
                    .has_value());
        QCOMPARE(readPngIhdr(png8_direct)[24], static_cast<unsigned char>(8));
        {
            std::ifstream tf(tif16_path, std::ios::binary);
            unsigned char magic[4]{};
            tf.read(reinterpret_cast<char*>(magic), 4);
            QVERIFY((magic[0] == 'I' && magic[1] == 'I' && magic[2] == 42) ||
                    (magic[0] == 'M' && magic[1] == 'M' && magic[3] == 42));
        }

        // 3c. Switch to 8-bit RGB via context menu -> Quick Save writes 8-bit PNG even on 10-bit clip
        std::filesystem::remove_all(qsave_dir, ec);
        {
            auto ctx = win.buildVideoContextMenu();
            QAction* bit8_act =
                findSubmenuAction(ctx.get(), QStringLiteral("Snapshot Bit Depth"),
                                  QStringLiteral("8-bit RGB"));
            QVERIFY(bit8_act != nullptr);
            bit8_act->trigger();
        }
        QCOMPARE(win.settings().video.snapshot_bit_depth, engine::SnapshotBitDepth::Bit8);
        {
            auto ctx = win.buildVideoContextMenu();
            QAction* qsave = nullptr;
            for (QAction* a : ctx->actions()) {
                if (a->text().contains(QStringLiteral("Quick Save PNG"))) {
                    qsave = a;
                    break;
                }
            }
            QVERIFY(qsave != nullptr);
            QVERIFY(qsave->text().contains(QStringLiteral("8-bit RGB")));
            qsave->trigger();
        }
        std::filesystem::path png_forced_8bit;
        waitForPng(qsave_dir, png_forced_8bit);
        QCOMPARE(readPngIhdr(png_forced_8bit)[24], static_cast<unsigned char>(8));
        QCOMPARE(readPngIhdr(png_forced_8bit)[25], static_cast<unsigned char>(2));

        // 3d. Switch to 8-bit clip and force 16-bit RGB via context menu -> writes 16-bit PNG & persists
        compiled_spy.clear();
        const std::string cur2 = win.editorPane()->utf8Text();
        win.editorPane()->editor()->replaceByteRange(
            0, cur2.size(), "ColorBarsHD(width=160, height=90)\nConvertToYUV420()\n");
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(compiled_spy.count() >= 1 &&
                                     win.tabManager()->activeTab()->last_frame != nullptr &&
                                     win.tabManager()->activeTab()->last_frame->format.bits_per_component == 8,
                                 8000);

        std::filesystem::remove_all(qsave_dir, ec);
        {
            auto ctx = win.buildVideoContextMenu();
            QAction* bit16_act =
                findSubmenuAction(ctx.get(), QStringLiteral("Snapshot Bit Depth"),
                                  QStringLiteral("16-bit RGB"));
            QVERIFY(bit16_act != nullptr);
            bit16_act->trigger();
        }
        QCOMPARE(win.settings().video.snapshot_bit_depth, engine::SnapshotBitDepth::Bit16);
        {
            auto ctx = win.buildVideoContextMenu();
            QAction* qsave = nullptr;
            for (QAction* a : ctx->actions()) {
                if (a->text().contains(QStringLiteral("Quick Save PNG"))) {
                    qsave = a;
                    break;
                }
            }
            QVERIFY(qsave != nullptr);
            QVERIFY(qsave->text().contains(QStringLiteral("16-bit RGB")));
            qsave->trigger();
        }
        std::filesystem::path png_forced_16bit;
        waitForPng(qsave_dir, png_forced_16bit);
        QCOMPARE(readPngIhdr(png_forced_16bit)[24], static_cast<unsigned char>(16));
        QCOMPARE(readPngIhdr(png_forced_16bit)[25], static_cast<unsigned char>(2));

        // Verify persistence in settings.ini
        const auto loaded = engine::AppSettings::load(settings_file);
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->video.snapshot_bit_depth, engine::SnapshotBitDepth::Bit16);

        clearTopMost(&win);
        win.close();
        std::filesystem::remove_all(tmp_dir, ec);
    }
};

}  // namespace avsprism::ui

QTEST_MAIN(avsprism::ui::UiSettingsTest)
#include "ui_settings_test.moc"
