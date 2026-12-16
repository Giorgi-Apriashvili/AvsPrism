#include "ui/MainWindow.h"
#include "ui/editor/CalltipWidget.h"
#include "ui/editor/CompletionPopup.h"
#include "ui/editor/HoverTooltipWidget.h"
#include "ui/panels/KeybindingsPage.h"
#include "ui/panels/SettingsDialog.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTest>

#include <chrono>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

void saveShot(QWidget* w, const QString& filename) {
    const QString dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
    if (dir.isEmpty() || w == nullptr) {
        return;
    }
    QDir().mkpath(dir);
    QApplication::processEvents();
    QTest::qWait(80);
    (void)w->grab().save(dir + QLatin1Char('/') + filename, "PNG");
}

}  // namespace

class KeybindingsUiTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QApplication::setWindowIcon(ThemeManager::makeAppIcon());
        ThemeManager::apply(*qApp, AppTheme::Dark);
    }

    void settingsKeybindingsEditorWorkflowAndScreenshots() {
        engine::AppSettings init;
        SettingsDialog dlg(init, AppTheme::Dark, SettingsPage::Keybindings);
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));

        auto* page = dlg.keybindingsPage();
        QVERIFY(page != nullptr);
        QCOMPARE(page->table()->rowCount(),
                 static_cast<int>(engine::allActionMetadata().size()));
        QVERIFY(!page->resetAllButton()->isEnabled());

        // Capture Dark & Light screenshots of the Keybindings settings page
        saveShot(&dlg, QStringLiteral("keybindings_dark.png"));

        ThemeManager::apply(*qApp, AppTheme::Light);
        dlg.applyTheme(AppTheme::Light);
        QApplication::processEvents();
        saveShot(&dlg, QStringLiteral("keybindings_light.png"));

        ThemeManager::apply(*qApp, AppTheme::Dark);
        dlg.applyTheme(AppTheme::Dark);
        QApplication::processEvents();

        // 1. Search filter narrows commands & shortcut strings cleanly
        page->searchEdit()->setText(QStringLiteral("Crop"));
        QVERIFY(page->table()->rowCount() >= 1);
        QVERIFY(page->table()->rowCount() < 10);
        page->searchEdit()->setText(QStringLiteral("F12"));
        QCOMPARE(page->table()->rowCount(), 1);
        QVERIFY(page->table()->item(0, 0)->text().contains(QStringLiteral("Go to Definition")));
        page->searchEdit()->clear();
        QCOMPARE(page->table()->rowCount(),
                 static_cast<int>(engine::allActionMetadata().size()));

        // 2. Category filter works
        const int preview_cat_idx =
            page->categoryCombo()->findData(static_cast<int>(engine::ActionCategory::PreviewFocus));
        QVERIFY(preview_cat_idx >= 0);
        page->categoryCombo()->setCurrentIndex(preview_cat_idx);
        QVERIFY(page->table()->rowCount() > 5);
        for (int r = 0; r < page->table()->rowCount(); ++r) {
            QCOMPARE(page->table()->item(r, 1)->text(), QStringLiteral("Preview"));
        }
        page->categoryCombo()->setCurrentIndex(0);  // All Categories

        // 3. Live keystroke capture: Esc cancels cleanly; F9 rebinds Reload Preview
        page->selectAction(engine::ActionId::FileReload);
        page->captureButton()->setRecording(true);
        QVERIFY(page->captureButton()->isRecording());
        {
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(page->captureButton(), &esc);
        }
        QVERIFY(!page->captureButton()->isRecording());
        QCOMPARE(page->keybindings().displayString(engine::ActionId::FileReload),
                 std::string("F5"));

        page->captureButton()->setRecording(true);
        {
            QKeyEvent f9(QEvent::KeyPress, Qt::Key_F9, Qt::NoModifier);
            QCoreApplication::sendEvent(page->captureButton(), &f9);
        }
        QVERIFY(!page->captureButton()->isRecording());
        QCOMPARE(page->keybindings().displayString(engine::ActionId::FileReload),
                 std::string("F9"));
        QVERIFY(page->resetActionButton()->isEnabled());
        QVERIFY(page->resetAllButton()->isEnabled());

        // 4. Scope-aware conflict detection + 1-click Reassign + conflict banner screenshot
        page->selectAction(engine::ActionId::ViewToggleTheme);
        page->captureButton()->setRecording(true);
        {
            QKeyEvent ctrl_b(QEvent::KeyPress, Qt::Key_B, Qt::ControlModifier);
            QCoreApplication::sendEvent(page->captureButton(), &ctrl_b);
        }
        QVERIFY(page->hasPendingConflict());
        QVERIFY(page->reassignButton()->isVisible());
        QVERIFY(page->statusLabel()->text().contains(QStringLiteral("Toggle Bookmark")));
        saveShot(&dlg, QStringLiteral("keybindings_conflict_dark.png"));

        page->reassignButton()->click();
        QVERIFY(!page->hasPendingConflict());
        QCOMPARE(page->keybindings().displayString(engine::ActionId::ViewToggleTheme),
                 std::string("Ctrl+B"));
        QVERIFY(page->keybindings().effectiveChords(engine::ActionId::VideoToggleBookmark).empty());

        // 5. Verify SettingsDialog::currentSettings() carries edits, then test Clear / Reset / Reset All
        const auto edited = dlg.currentSettings();
        QCOMPARE(edited.keybindings.displayString(engine::ActionId::FileReload), std::string("F9"));
        QCOMPARE(edited.keybindings.displayString(engine::ActionId::ViewToggleTheme),
                 std::string("Ctrl+B"));

        page->selectAction(engine::ActionId::FileReload);
        page->clearButton()->click();
        QVERIFY(page->keybindings().effectiveChords(engine::ActionId::FileReload).empty());

        page->resetActionButton()->click();
        QCOMPARE(page->keybindings().displayString(engine::ActionId::FileReload),
                 std::string("F5"));

        page->resetAllButton()->click();
        QCOMPARE(page->keybindings().customizedCount(), std::size_t{0});
        QVERIFY(!page->resetAllButton()->isEnabled());
    }

    void liveRuntimeRebindingAcrossEditorPreviewMenusAndEventFilter() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Verify Edit -> Keyboard Shortcuts... menu action exists with default Ctrl+Alt+K
        auto* act_keys = win.registeredAction(engine::ActionId::EditKeybindings);
        QVERIFY(act_keys != nullptr);
        QCOMPARE(act_keys->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_K));

        // Apply custom bindings across Editor, Global, Tabbing, and Preview Focus scopes
        auto cfg = win.settings();
        cfg.keybindings.setBinding(engine::ActionId::FileReload, {engine::kModNone, engine::vk::F9});
        cfg.keybindings.setBinding(engine::ActionId::EditToggleComment, {engine::kModCtrl, 'K'});
        cfg.keybindings.setBinding(engine::ActionId::FileNextTab, {engine::kModCtrl, 'J'});
        cfg.keybindings.setBinding(engine::ActionId::PreviewZoomFit, {engine::kModNone, 'Z'});
        cfg.keybindings.setBinding(engine::ActionId::ViewToggleTheme,
                                   {engine::kModCtrl | engine::kModAlt, 'D'});
        win.applySettings(cfg, /*persist=*/false);
        QApplication::processEvents();

        // 1. Registered menu QAction + dynamic video context menu labels reflect custom shortcuts
        QCOMPARE(win.registeredAction(engine::ActionId::FileReload)->shortcut(),
                 QKeySequence(Qt::Key_F9));
        QCOMPARE(win.registeredAction(engine::ActionId::ViewToggleTheme)->shortcut(),
                 QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_D));
        auto ctx_menu = win.buildVideoContextMenu();
        bool found_f9_refresh = false;
        for (QAction* a : ctx_menu->actions()) {
            if (a->text().contains(QStringLiteral("Refresh Preview")) &&
                a->text().contains(QStringLiteral("\tF9"))) {
                found_f9_refresh = true;
            }
        }
        QVERIFY(found_f9_refresh);

        // 2. Native Win32 Scintilla live rebinding: Toggle Comment on Ctrl+K, NOT Ctrl+Q
        win.editorPane()->setText(QStringLiteral("ColorBarsHD()\n"));
        win.editorPane()->gotoLineColumn(1, 1);
        QVERIFY(!win.editorPane()->editor()->processShortcutKey('Q', true, false, false));
        QVERIFY(win.editorPane()->text().startsWith(QStringLiteral("ColorBarsHD")));
        QVERIFY(win.editorPane()->editor()->processShortcutKey('K', true, false, false));
        QVERIFY(win.editorPane()->text().startsWith(QStringLiteral("# ColorBarsHD")));

        // 3. Reload Preview from Scintilla fires on F9, NOT F5
        QSignalSpy compile_spy(win.tabManager(), &TabManager::tabCompiled);
        QVERIFY(!win.editorPane()->editor()->processShortcutKey(engine::vk::F5, false, false, false));
        QVERIFY(win.editorPane()->editor()->processShortcutKey(engine::vk::F9, false, false, false));
        QTRY_VERIFY_WITH_TIMEOUT(compile_spy.count() >= 1, 6000);

        // 4. MainWindow::eventFilter routes custom Next Tab (Ctrl+J) even when Preview has focus
        win.registeredAction(engine::ActionId::FileNewTab)->trigger();
        QApplication::processEvents();
        QVERIFY(win.tabManager()->count() >= 2);
        const int idx_before = win.tabManager()->activeIndex();
        {
            QKeyEvent next_ev(QEvent::KeyPress, Qt::Key_J, Qt::ControlModifier);
            QCoreApplication::sendEvent(win.previewPane()->viewport()->canvasWidget(), &next_ev);
        }
        QVERIFY(win.tabManager()->activeIndex() != idx_before);

        // 5. VideoViewport Preview Focus rebinding: ZoomFit fires on 'Z', NOT 'F'
        win.previewPane()->viewport()->setZoomPercent(200.0);
        QVERIFY(!win.previewPane()->viewport()->viewportState().fit_to_window);
        {
            QKeyEvent old_f(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
            QCoreApplication::sendEvent(win.previewPane()->viewport()->canvasWidget(), &old_f);
        }
        QVERIFY(!win.previewPane()->viewport()->viewportState().fit_to_window);
        {
            QKeyEvent new_z(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier);
            QCoreApplication::sendEvent(win.previewPane()->viewport()->canvasWidget(), &new_z);
        }
        QVERIFY(win.previewPane()->viewport()->viewportState().fit_to_window);
    }

    void numberKeyTabSwitchingAcrossPreviewTimelineAndEditor() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Ensure 3 distinct tabs exist with matching clip lengths for shared timeline
        win.editorPane()->setText(QStringLiteral("BlankClip(length=120, width=320, height=240)\n"));
        win.triggerReload();
        win.registeredAction(engine::ActionId::FileNewTab)->trigger();
        win.editorPane()->setText(
            QStringLiteral("BlankClip(length=120, width=320, height=240, color=$204060)\n"));
        win.triggerReload();
        win.registeredAction(engine::ActionId::FileNewTab)->trigger();
        win.editorPane()->setText(
            QStringLiteral("BlankClip(length=120, width=320, height=240, color=$604020)\n"));
        win.triggerReload();
        QCOMPARE(win.tabManager()->count(), 3);

        // Wait for all 3 tabs to compile their 120-frame scripts, then jump to frame 12
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->tabAt(0)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(0)->clip_info->num_frames == 120 &&
                                     win.tabManager()->tabAt(1)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(1)->clip_info->num_frames == 120 &&
                                     win.tabManager()->tabAt(2)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(2)->clip_info->num_frames == 120,
                                 8000);
        win.selectTab(0);
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab()->last_frame != nullptr, 4000);
        win.previewPane()->jumpToFrame(12);
        QTRY_COMPARE_WITH_TIMEOUT(win.previewPane()->timeline()->currentFrame(), 12, 4000);
        QCOMPARE(win.tabManager()->activeIndex(), 0);

        // 1. Bare 1..3 (and Keypad digits) while VideoViewport has focus switch tabs & keep focus
        win.previewPane()->focusPreview();
        QApplication::processEvents();
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

        auto sendPreviewKey = [&](int key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QKeyEvent ev(QEvent::KeyPress, key, mods);
            QCoreApplication::sendEvent(win.previewPane()->viewport()->canvasWidget(), &ev);
            QApplication::processEvents();
        };

        sendPreviewKey(Qt::Key_2);
        QCOMPARE(win.tabManager()->activeIndex(), 1);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());
        QCOMPARE(win.tabManager()->activeTab()->current_frame, 12);

        sendPreviewKey(Qt::Key_3);
        QCOMPARE(win.tabManager()->activeIndex(), 2);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

        sendPreviewKey(Qt::Key_1);
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

        // Numpad 2 (KeypadModifier) also switches to Tab 2
        sendPreviewKey(Qt::Key_2, Qt::KeypadModifier);
        QCOMPARE(win.tabManager()->activeIndex(), 1);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

        // Out-of-range digits (5, 9) are clean no-ops
        sendPreviewKey(Qt::Key_5);
        sendPreviewKey(Qt::Key_9);
        QCOMPARE(win.tabManager()->activeIndex(), 1);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

        // 2. Bare 1..3 while TimelineWidget has focus switch tabs & keep timeline focused
        win.previewPane()->timeline()->setFocus();
        QApplication::processEvents();
        QVERIFY(win.previewPane()->timeline()->hasFocus());
        {
            QKeyEvent k3(QEvent::KeyPress, Qt::Key_3, Qt::NoModifier);
            QCoreApplication::sendEvent(win.previewPane()->timeline(), &k3);
            QApplication::processEvents();
        }
        QCOMPARE(win.tabManager()->activeIndex(), 2);
        QVERIFY(win.previewPane()->timeline()->hasFocus());
        {
            QKeyEvent k1(QEvent::KeyPress, Qt::Key_1, Qt::NoModifier);
            QCoreApplication::sendEvent(win.previewPane()->timeline(), &k1);
            QApplication::processEvents();
        }
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QVERIFY(win.previewPane()->timeline()->hasFocus());

        // 3. In Scintilla Editor: bare 1, 2, 3 type into script; Alt+3 switches tabs & swallows WM_SYSCHAR
        win.editorPane()->focusEditor();
        QApplication::processEvents();
        win.editorPane()->setText(QStringLiteral("# "));
        win.editorPane()->gotoLineColumn(1, 3);
#ifdef _WIN32
        auto* sci = static_cast<HWND>(win.editorPane()->editor()->nativeScintillaHwnd());
        QVERIFY(sci != nullptr);
        for (wchar_t d : {L'1', L'2', L'3'}) {
            SendMessageW(sci, WM_KEYDOWN, static_cast<WPARAM>(d), 0);
            SendMessageW(sci, WM_CHAR, static_cast<WPARAM>(d), 0);
            SendMessageW(sci, WM_KEYUP, static_cast<WPARAM>(d), 0);
        }
        QApplication::processEvents();
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QCOMPARE(win.editorPane()->text(), QStringLiteral("# 123"));

        // Authentic Win32 Alt+3 (WM_SYSKEYDOWN + WM_SYSCHAR with context bit 29 set)
        const LPARAM alt_lp = static_cast<LPARAM>(1LL << 29);
        SendMessageW(sci, WM_SYSKEYDOWN, static_cast<WPARAM>('3'), alt_lp);
        SendMessageW(sci, WM_SYSCHAR, static_cast<WPARAM>(L'3'), alt_lp);
        SendMessageW(sci, WM_KEYUP, static_cast<WPARAM>('3'), 0);
        QApplication::processEvents();
        QCOMPARE(win.tabManager()->activeIndex(), 2);
        QVERIFY(win.editorPane()->editor()->hasEditorFocus());

        // Verify WM_SYSCHAR reset swallow_next_char_ so typing 'X' immediately afterward works
        win.editorPane()->setText(QStringLiteral("# "));
        win.editorPane()->gotoLineColumn(1, 3);
        SendMessageW(sci, WM_KEYDOWN, static_cast<WPARAM>('X'), 0);
        SendMessageW(sci, WM_CHAR, static_cast<WPARAM>(L'X'), 0);
        SendMessageW(sci, WM_KEYUP, static_cast<WPARAM>('X'), 0);
        QApplication::processEvents();
        QCOMPARE(win.editorPane()->text(), QStringLiteral("# X"));
#endif

        // 4. Global Alt+1 / Alt+2 work from VideoViewport and ToolDrawer via MainWindow::eventFilter
        win.previewPane()->focusPreview();
        QApplication::processEvents();
        sendPreviewKey(Qt::Key_1, Qt::AltModifier);
        QCOMPARE(win.tabManager()->activeIndex(), 0);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

        {
            QKeyEvent alt2(QEvent::KeyPress, Qt::Key_2, Qt::AltModifier);
            QCoreApplication::sendEvent(win.toolDrawer(), &alt2);
            QApplication::processEvents();
        }
        QCOMPARE(win.tabManager()->activeIndex(), 1);

        // 5. Live rebinding PreviewTab2 -> '8' takes effect immediately
        auto cfg = win.settings();
        cfg.keybindings.setBinding(engine::ActionId::PreviewTab2, {engine::kModNone, '8'});
        win.applySettings(cfg, /*persist=*/false);
        QApplication::processEvents();

        win.selectTab(0);
        win.previewPane()->focusPreview();
        QApplication::processEvents();
        sendPreviewKey(Qt::Key_2);
        QCOMPARE(win.tabManager()->activeIndex(), 0);  // old '2' no longer switches to Tab 2
        sendPreviewKey(Qt::Key_8);
        QCOMPARE(win.tabManager()->activeIndex(), 1);  // new '8' switches to Tab 2

        // 6. Out-of-range & Empty State safety (closing all tabs then pressing Alt+1 is a safe no-op)
        while (win.tabManager()->count() > 0) {
            win.registeredAction(engine::ActionId::FileCloseTab)->trigger();
        }
        QVERIFY(win.isEmptyState());
        {
            QKeyEvent alt1(QEvent::KeyPress, Qt::Key_1, Qt::AltModifier);
            QCoreApplication::sendEvent(win.emptyStateWidget(), &alt1);
            QApplication::processEvents();
        }
        QVERIFY(win.isEmptyState());
    }

    void floatingDialogsAndProcessExitCleanShutdown() {
        // Part A: In-process floating tool dialogs & popups never block quitOnLastWindowClosed,
        // and closing MainWindow hides them and releases cached frames immediately.
        {
            MainWindowOptions opts;
            opts.enable_session_persistence = false;
            opts.initial_theme = AppTheme::Dark;
            opts.theme_override = true;
            MainWindow win(opts);
            win.show();
            QVERIFY(QTest::qWaitForWindowExposed(&win));

            // Wait for Demo.avs frame 0 to populate FrameCache
            QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                         win.tabManager()->activeTab()->clip_info.has_value() &&
                                         win.tabManager()->activeTab()->cache->stats().used_bytes > 0,
                                     8000);

            win.openCropEditor();
            win.openResizeCalculator();
            win.openAudioTrimHelper();
            QApplication::processEvents();

            QVERIFY(win.cropEditorDialog() != nullptr);
            QVERIFY(win.cropEditorDialog()->isVisible());
            QVERIFY(!win.cropEditorDialog()->testAttribute(Qt::WA_QuitOnClose));

            QVERIFY(win.resizeCalculatorDialog() != nullptr);
            QVERIFY(win.resizeCalculatorDialog()->isVisible());
            QVERIFY(!win.resizeCalculatorDialog()->testAttribute(Qt::WA_QuitOnClose));

            QVERIFY(win.audioTrimDialog() != nullptr);
            QVERIFY(win.audioTrimDialog()->isVisible());
            QVERIFY(!win.audioTrimDialog()->testAttribute(Qt::WA_QuitOnClose));

            CalltipWidget calltip(&win);
            CompletionPopup popup(&win);
            HoverTooltipWidget hover(&win);
            QVERIFY(!calltip.testAttribute(Qt::WA_QuitOnClose));
            QVERIFY(!popup.testAttribute(Qt::WA_QuitOnClose));
            QVERIFY(!hover.testAttribute(Qt::WA_QuitOnClose));

            win.close();
            QApplication::processEvents();

            QVERIFY(!win.cropEditorDialog()->isVisible());
            QVERIFY(!win.resizeCalculatorDialog()->isVisible());
            QVERIFY(!win.audioTrimDialog()->isVisible());
            QCOMPARE(win.tabManager()->activeTab()->cache->stats().used_bytes,
                     static_cast<std::size_t>(0));

            for (QWidget* top : QApplication::topLevelWidgets()) {
                if (top->isVisible()) {
                    QVERIFY(!top->testAttribute(Qt::WA_QuitOnClose));
                }
            }
            QVERIFY(win.shutdownForProcessExit(std::chrono::milliseconds(1500)));
        }

#ifdef _WIN32
        // Part B: Real AvsPrism.exe subprocess exits cleanly (code 0) when MainWindow receives WM_CLOSE
        const QString exe_path =
            QCoreApplication::applicationDirPath() + QStringLiteral("/AvsPrism.exe");
        if (QFileInfo::exists(exe_path)) {
            QProcess proc;
            proc.start(exe_path, {QStringLiteral("--no-session")});
            QVERIFY(proc.waitForStarted(5000));

            struct FindCtx {
                DWORD pid = 0;
                HWND hwnd = nullptr;
            };
            FindCtx ctx{static_cast<DWORD>(proc.processId()), nullptr};
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (ctx.hwnd == nullptr && std::chrono::steady_clock::now() < deadline) {
                EnumWindows(
                    [](HWND h, LPARAM lp) -> BOOL {
                        auto* c = reinterpret_cast<FindCtx*>(lp);
                        DWORD wpid = 0;
                        GetWindowThreadProcessId(h, &wpid);
                        if (wpid == c->pid && IsWindowVisible(h) && GetWindow(h, GW_OWNER) == nullptr) {
                            c->hwnd = h;
                            return FALSE;
                        }
                        return TRUE;
                    },
                    reinterpret_cast<LPARAM>(&ctx));
                if (ctx.hwnd == nullptr) {
                    QTest::qWait(50);
                }
            }
            QVERIFY2(ctx.hwnd != nullptr, "Timed out waiting for AvsPrism.exe main window");
            PostMessageW(ctx.hwnd, WM_CLOSE, 0, 0);
            QVERIFY2(proc.waitForFinished(5000),
                     "AvsPrism.exe stayed alive after WM_CLOSE instead of exiting cleanly");
            QCOMPARE(proc.exitStatus(), QProcess::NormalExit);
            QCOMPARE(proc.exitCode(), 0);
        }
#endif
    }
};

}  // namespace avsprism::ui

QTEST_MAIN(avsprism::ui::KeybindingsUiTest)
#include "ui_keybindings_test.moc"
