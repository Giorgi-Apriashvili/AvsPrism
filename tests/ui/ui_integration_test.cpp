#include "ui/MainWindow.h"
#include "ui/editor/CalltipWidget.h"
#include "ui/editor/CompletionPopup.h"
#include "ui/panels/CommandPalette.h"
#include "ui/panels/PluginManagerDialog.h"
#include "ui/panels/SettingsDialog.h"

#include <QApplication>
#include <QCursor>
#include <QDir>
#include <QGuiApplication>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
#include <QScreen>
#include <QTest>
#include <QToolTip>
#include <QtTest/QSignalSpy>

#ifdef _WIN32
#include <dwmapi.h>
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

void raiseAndPosition(QWidget* w, int x = 40, int y = 30) {
    if (w == nullptr) {
        return;
    }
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

void captureWindowIfRequested(QWidget* w, const QString& filename) {
    const QString dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
    if (dir.isEmpty() || w == nullptr) {
        return;
    }
    QDir().mkpath(dir);
    QApplication::processEvents();
    QTest::qWait(180);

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

void sendNativeKey(void* raw_hwnd, unsigned int vk, wchar_t ch = 0) {
#ifdef _WIN32
    auto* hwnd = static_cast<HWND>(raw_hwnd);
    if (hwnd == nullptr) {
        return;
    }
    SendMessageW(hwnd, WM_KEYDOWN, static_cast<WPARAM>(vk), 0);
    if (ch != 0) {
        SendMessageW(hwnd, WM_CHAR, static_cast<WPARAM>(ch), 0);
    }
    SendMessageW(hwnd, WM_KEYUP, static_cast<WPARAM>(vk), 0);
#else
    (void)raw_hwnd;
    (void)vk;
    (void)ch;
#endif
}

}  // namespace

class UiIntegrationTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QApplication::setWindowIcon(ThemeManager::makeAppIcon());
        ThemeManager::apply(*qApp, AppTheme::Dark);
    }

    void fullWorkflowAndVisualTour() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;

        MainWindow win(opts);
        win.show();
        raiseAndPosition(&win);

        // 1. Default layout must be vertical: Editor ABOVE, Video Preview BELOW
        QCOMPARE(win.workspaceSplitter()->orientation(), Qt::Vertical);
        QVERIFY(win.editorPane()->height() >= 150);
        QVERIFY(win.previewPane()->height() >= 250);
        QVERIFY(win.editorPane()->geometry().y() < win.previewPane()->geometry().y());

        // Wait for initial AviSynth+ compile + first frame + background plugin scan
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);
        QTRY_VERIFY_WITH_TIMEOUT(win.autocompleteEngine().snapshotCatalog().size() >= 100, 12000);
        QVERIFY(!win.previewPane()->viewport()->isErrorBannerVisible());

        QCursor::setPos(0, 0);
        QToolTip::hideText();
        QTest::qWait(80);
        captureWindowIfRequested(&win, QStringLiteral("01_dark_main.png"));

        // 2. Autocomplete popup + Enter acceptance (no stray newline!) + Calltip
        win.editorPane()->focusEditor();
        QTest::qWait(80);
        const QString base_script = win.editorPane()->text();
        win.editorPane()->setText(base_script + QStringLiteral("Bicub"));
        win.editorPane()->gotoLineColumn(10, 6);
        win.editorPane()->triggerCompletion();
        QTest::qWait(140);

        auto* popup = win.editorPane()->completionPopup();
        QVERIFY2(popup->isVisible(), "CompletionPopup should open for 'Bicub'");
        const auto* cur_item = popup->currentItem();
        QVERIFY(cur_item != nullptr);
        QVERIFY(cur_item->label.starts_with("Bicubic") || cur_item->label.starts_with("bicubic"));

        captureWindowIfRequested(&win, QStringLiteral("02_autocomplete_popup.png"));

        // Send authentic Win32 WM_KEYDOWN VK_RETURN + WM_CHAR '\r' to Scintilla HWND
        void* sci = win.editorPane()->editor()->nativeScintillaHwnd();
        sendNativeKey(sci, VK_RETURN, L'\r');
        QTest::qWait(140);

        const QString after_accept = win.editorPane()->text();
        QVERIFY2(after_accept.contains(QStringLiteral("BicubicResize()")),
                 qPrintable(QStringLiteral("Expected BicubicResize(), got: ") + after_accept));
        QVERIFY2(!after_accept.contains(QStringLiteral("BicubicResize(\n")),
                 "Enter accepting completion must NOT insert a stray newline!");
        QVERIFY2(win.editorPane()->calltipWidget()->isVisible(),
                 "CalltipWidget should display signature inside BicubicResize()");

        captureWindowIfRequested(&win, QStringLiteral("03_calltip_active.png"));

        // Numeric decimal dot suppression: Tweak(sat=1. must NOT trigger completion popup
        win.editorPane()->hidePopups();
        win.editorPane()->setText(base_script + QStringLiteral("Tweak(sat=1."));
        win.editorPane()->gotoLineColumn(10, 13);
        QTest::qWait(80);
        QVERIFY2(!popup->isVisible(), "Decimal literal '1.' must not open completion popup");

        // Restore clean demo script
        win.editorPane()->setText(base_script);
        win.triggerReload();
        QTest::qWait(250);

        // 3. Keyboard shortcuts & Editor <-> Video focus handoff
        win.toggleFocus();
        QTest::qWait(100);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

        const int start_frame = win.previewPane()->timeline()->currentFrame();
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Right);
        QTest::qWait(120);
        QCOMPARE(win.previewPane()->timeline()->currentFrame(), start_frame + 1);

        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Right, Qt::ShiftModifier);
        QTest::qWait(120);
        QVERIFY(win.previewPane()->timeline()->currentFrame() >= start_frame + 20);

        const int after_jump = win.previewPane()->timeline()->currentFrame();
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Left);
        QTest::qWait(100);
        QCOMPARE(win.previewPane()->timeline()->currentFrame(), after_jump - 1);

        // Space toggles playback cleanly
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Space);
        QTest::qWait(140);
        QCOMPARE(win.previewPane()->playback().state(), engine::PlaybackState::Playing);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Space);
        QTest::qWait(100);
        QCOMPARE(win.previewPane()->playback().state(), engine::PlaybackState::Paused);

        // Esc returns focus from preview back to editor
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Escape);
        QTest::qWait(100);
        QVERIFY(win.editorPane()->editor()->hasEditorFocus());

        // 4. Slider in-place update preserves Scintilla Undo stack
        const QString before_slider = win.editorPane()->text();
        QString modified = before_slider;
        modified.replace(QStringLiteral("0.0 % 1.0"), QStringLiteral("45.0 % 1.0"));
        win.editorPane()->setTextPreservingState(modified);
        QCOMPARE(win.editorPane()->text(), modified);
        win.editorPane()->editor()->undo();
        QCOMPARE(win.editorPane()->text(), before_slider);

        // 5. Inline error strip (not occluded by D3D11) + Diagnostics drawer
        win.editorPane()->setText(QStringLiteral("ColorBarsHD()\nUnknownFilterXYZ(123)\n"));
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(win.previewPane()->viewport()->isErrorBannerVisible(), 4000);
        win.toolDrawer()->openPage(4);  // Diagnostics
        QTest::qWait(150);
        captureWindowIfRequested(&win, QStringLiteral("04_error_diagnostics.png"));

        // Recover with valid script
        win.editorPane()->setText(base_script);
        win.triggerReload();
        QTRY_VERIFY_WITH_TIMEOUT(!win.previewPane()->viewport()->isErrorBannerVisible(), 4000);
        QTest::qWait(200);

        // 6. Visual Tour of GPU Scopes, Inspector, Crop & Trim + Timeline markers, Light theme & Dialogs
        win.toolDrawer()->openPage(2);  // GPU Scopes
        QTest::qWait(350);
        captureWindowIfRequested(&win, QStringLiteral("05_gpu_scopes.png"));

        win.toolDrawer()->openPage(1);  // Inspector
        QTest::qWait(200);
        captureWindowIfRequested(&win, QStringLiteral("06_inspector.png"));

        win.toolDrawer()->openPage(3);  // Crop & Trim
        win.cropTrimPanel()->setCurrentFrame(12000);
        win.cropTrimPanel()->toggleBookmarkAtCurrent();
        win.cropTrimPanel()->setCurrentFrame(48000);
        win.cropTrimPanel()->toggleBookmarkAtCurrent();
        win.cropTrimPanel()->bookmarkManager().addTrimRange(15000, 42000);
        win.previewPane()->timeline()->setTrimRanges(
            win.cropTrimPanel()->bookmarkManager().trimRanges());
        win.previewPane()->jumpToFrame(24000);
        QTest::qWait(250);
        captureWindowIfRequested(&win, QStringLiteral("07_crop_trim_timeline.png"));

        // Light theme capture
        win.toolDrawer()->openPage(0);  // Sliders
        win.applyTheme(AppTheme::Light);
        QTest::qWait(250);
        captureWindowIfRequested(&win, QStringLiteral("08_light_theme.png"));

        // Back to Dark theme + Command Palette + Plugin Manager captures
        win.applyTheme(AppTheme::Dark);
        QTest::qWait(180);

        QList<QAction*> all_actions;
        for (QAction* top : win.menuBar()->actions()) {
            if (auto* menu = top->menu()) {
                all_actions.append(menu->actions());
            }
        }
        {
            CommandPalette pal(all_actions, AppTheme::Dark, &win);
            pal.show();
            QTest::qWait(140);
            if (auto* edit = pal.findChild<QLineEdit*>()) {
                edit->setText(QStringLiteral("frame"));
            }
            QTest::qWait(120);
            captureWindowIfRequested(&win, QStringLiteral("09_command_palette.png"));
            pal.close();
        }
        {
            PluginManagerDialog pm(AppTheme::Dark, &win);
            pm.setCatalog(win.autocompleteEngine().snapshotCatalog(), &win.functionDocs());
            pm.show();
            QTest::qWait(140);
            if (auto* edit = pm.findChild<QLineEdit*>()) {
                edit->setText(QStringLiteral("Tweak"));
            }
            QTest::qWait(140);
            captureWindowIfRequested(&win, QStringLiteral("10_plugin_catalog.png"));
            pm.close();
        }

        // 7. Bottom activity progress bar + Video Preview right-click context menu verification
        win.beginActivity("test_index", QStringLiteral("Indexing clip.mkv (FFMS2)..."));
        QCOMPARE(win.activityProgressBar()->minimum(), 0);
        QCOMPARE(win.activityProgressBar()->maximum(), 0);
        QVERIFY(win.activityStatusLabel()->text().contains(QStringLiteral("Indexing clip.mkv")));

        auto ctx_menu = win.buildVideoContextMenu();
        QVERIFY(ctx_menu != nullptr);
        QMenu* display_sub = nullptr;
        for (QAction* act : ctx_menu->actions()) {
            if (act->menu() && act->text() == QStringLiteral("Display")) {
                display_sub = act->menu();
                break;
            }
        }
        QVERIFY2(display_sub != nullptr, "Video context menu must contain Display submenu");

        // Verify Display -> Flip -> Flip Vertically updates ViewportState
        QAction* flip_v_act = nullptr;
        for (QAction* a : display_sub->actions()) {
            if (a->menu() && a->text() == QStringLiteral("Flip")) {
                for (QAction* fa : a->menu()->actions()) {
                    if (fa->text() == QStringLiteral("Flip Vertically")) {
                        flip_v_act = fa;
                    }
                }
            }
        }
        QVERIFY(flip_v_act != nullptr);
        flip_v_act->trigger();
        QVERIFY(win.previewPane()->viewport()->viewportState().flip_vertical);
        flip_v_act->trigger();
        QVERIFY(!win.previewPane()->viewport()->viewportState().flip_vertical);

        // Capture live screenshot showing both the right-click context menu + active progress bar
        const QPoint vp_center =
            win.previewPane()->viewport()->mapToGlobal(QPoint(180, 30));
        ctx_menu->popup(vp_center);
        QTest::qWait(180);
        captureWindowIfRequested(&win, QStringLiteral("11_context_menu_progress.png"));
        ctx_menu->close();

        win.endActivity("test_index");
        QCOMPARE(win.activityProgressBar()->maximum(), 100);
        QCOMPARE(win.activityProgressBar()->value(), 0);
        QCOMPARE(win.activityStatusLabel()->text(), QStringLiteral("Ready"));

        // 8. Global tabbing shortcuts work regardless of focus (Video, Timeline, or Editor)
        win.previewPane()->focusPreview();
        QTest::qWait(80);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_N, Qt::ControlModifier);
        QTest::qWait(120);
        QCOMPARE(win.tabManager()->count(), 2);
        QCOMPARE(win.tabManager()->activeIndex(), 1);

        // Ctrl+Tab and Ctrl+Shift+Tab from Video/Timeline focus cycle tabs cleanly
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Tab, Qt::ControlModifier);
        QTest::qWait(80);
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_Backtab,
                        Qt::ControlModifier | Qt::ShiftModifier);
        QTest::qWait(80);
        QCOMPARE(win.tabManager()->activeIndex(), 1);

        // Ctrl+PageUp / Ctrl+PageDown from Video/Timeline focus cycle tabs cleanly
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageUp, Qt::ControlModifier);
        QTest::qWait(80);
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_PageDown, Qt::ControlModifier);
        QTest::qWait(80);
        QCOMPARE(win.tabManager()->activeIndex(), 1);

        // Ctrl+W closes active tab from Video/Timeline focus
        QTest::keyClick(win.previewPane()->timeline(), Qt::Key_W, Qt::ControlModifier);
        QTest::qWait(100);
        QCOMPARE(win.tabManager()->count(), 1);
        QCOMPARE(win.tabManager()->activeIndex(), 0);

        // 9. Ctrl+Q toggles line comment (AvsPmod shortcut)
        win.editorPane()->gotoLineColumn(3, 1);
        win.editorPane()->toggleComment();
        QVERIFY(win.editorPane()->text().contains(QStringLiteral("# ColorBarsHD")));
        win.editorPane()->toggleComment();
        QVERIFY(!win.editorPane()->text().contains(QStringLiteral("# ColorBarsHD")));

        // 10. SettingsDialog: Video & Preview + Updates & About + live apply
        {
            SettingsDialog dlg(win.settings(), AppTheme::Dark, SettingsPage::Video, &win);
            dlg.show();
            raiseAndPosition(&dlg, 140, 100);
            captureWindowIfRequested(&dlg, QStringLiteral("12_settings_video.png"));
            QCOMPARE(dlg.currentSettings().video.shared_timeline, true);

            dlg.selectPage(SettingsPage::Updates);
            QTest::qWait(80);
            captureWindowIfRequested(&dlg, QStringLiteral("13_settings_updates.png"));

            auto updated_settings = dlg.currentSettings();
            updated_settings.video.mouse_wheel = engine::WheelFunction::FrameStepCtrlZoom;
            updated_settings.video.focus_preview_on_refresh = true;
            win.applySettings(updated_settings, /*persist=*/false);
            QCOMPARE(win.settings().video.mouse_wheel, engine::WheelFunction::FrameStepCtrlZoom);
            QCOMPARE(win.settings().video.focus_preview_on_refresh, true);
            dlg.close();
        }

        // 11. Inline Find & Replace bar (Ctrl+H)
        win.editorPane()->openFindBar(true);
        QTest::qWait(80);
        captureWindowIfRequested(&win, QStringLiteral("14_find_replace_bar.png"));
        QVERIFY(win.editorPane()->editor()->findNext(QStringLiteral("ColorBarsHD"), false, false,
                                                     false));

        // 12. Horizontal Split layout (Editor Left, Video Right) + Compare SplitWipe
        {
            auto hs = win.settings();
            hs.editor.vertical_split = false;
            win.applySettings(hs, /*persist=*/false);
            QCOMPARE(win.workspaceSplitter()->orientation(), Qt::Horizontal);
            QTest::qWait(100);
            captureWindowIfRequested(&win, QStringLiteral("15_horizontal_split.png"));

            // Pin active frame as Compare B & enable SplitWipe
            if (auto* tab = win.tabManager()->activeTab(); tab && tab->last_frame) {
                win.previewPane()->presentCompareFrame(tab->last_frame);
                auto st = win.previewPane()->viewport()->viewportState();
                st.compare_mode = render::CompareMode::SplitWipe;
                st.split_pos = 0.5f;
                win.previewPane()->applyViewportState(st);
                QTest::qWait(80);
                captureWindowIfRequested(&win, QStringLiteral("16_compare_split_wipe.png"));
                st.compare_mode = render::CompareMode::Single;
                win.previewPane()->applyViewportState(st);
                win.previewPane()->clearCompareFrame();
            }

            hs.editor.vertical_split = true;
            win.applySettings(hs, /*persist=*/false);
            QCOMPARE(win.workspaceSplitter()->orientation(), Qt::Vertical);
        }

        // 13. GPU Scopes (Waveform & Vectorscope) + Macros & CLI drawer pages
        win.toolDrawer()->openPage(2);  // GPU Scopes
        QTest::qWait(60);
        for (auto* btn : win.scopePanel()->findChildren<QToolButton*>()) {
            if (btn->text() == QStringLiteral("Wave")) {
                btn->click();
                QTest::qWait(100);
                captureWindowIfRequested(&win, QStringLiteral("17_scopes_waveform.png"));
            } else if (btn->text() == QStringLiteral("Vector")) {
                btn->click();
                QTest::qWait(100);
                captureWindowIfRequested(&win, QStringLiteral("18_scopes_vectorscope.png"));
            }
        }

        win.toolDrawer()->openPage(5);  // Macros & CLI
        QTest::qWait(80);
        captureWindowIfRequested(&win, QStringLiteral("19_macros_cli.png"));

        // 14. Determinate progress bar & flash status message
        win.beginActivity("unit_pct", QStringLiteral("Encoding pass 1 (65%)..."), 0, 65);
        QTest::qWait(60);
        QCOMPARE(win.activityProgressBar()->maximum(), 100);
        QCOMPARE(win.activityProgressBar()->value(), 65);
        QVERIFY(win.activityStatusLabel()->text().contains(QStringLiteral("Encoding pass 1")));
        win.endActivity("unit_pct");
        QTest::qWait(40);
        QCOMPARE(win.activityProgressBar()->value(), 0);
        win.flashStatusMessage(QStringLiteral("All UI checks passed"), 1000);
        QVERIFY(win.activityStatusLabel()->text().contains(QStringLiteral("All UI checks passed")));

#ifdef _WIN32
        if (auto* hwnd = reinterpret_cast<HWND>(win.winId())) {
            SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        }
#endif
        win.close();
    }
};

}  // namespace avsprism::ui

QTEST_MAIN(avsprism::ui::UiIntegrationTest)
#include "ui_integration_test.moc"
