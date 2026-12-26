#include "ui/MainWindow.h"
#include "ui/editor/ExternalChangeBar.h"
#include "ui/editor/HoverTooltipWidget.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
#include <QPushButton>
#include <QTest>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

struct TempScriptWorkspace {
    std::filesystem::path root;

    TempScriptWorkspace() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = std::filesystem::temp_directory_path() /
               ("avsprism_nav_ui_test_" + std::to_string(stamp));
        std::filesystem::create_directories(root);
    }

    ~TempScriptWorkspace() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }

    std::filesystem::path write(const std::filesystem::path& rel, std::string_view text) const {
        const auto full = root / rel;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream out(full, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        return full;
    }
};

void saveCardShot(QWidget* w, const QString& filename) {
    const QString dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
    if (dir.isEmpty() || w == nullptr || !w->isVisible()) {
        return;
    }
    QDir().mkpath(dir);
    QApplication::processEvents();
    QTest::qWait(80);
    (void)w->grab().save(dir + QLatin1Char('/') + filename, "PNG");
}

QAction* findMenuAction(QMenuBar* bar, const QString& menu_substr, const QString& action_substr) {
    for (QAction* ma : bar->actions()) {
        if (!ma->text().contains(menu_substr, Qt::CaseInsensitive) || ma->menu() == nullptr) {
            continue;
        }
        for (QAction* act : ma->menu()->actions()) {
            if (act->text().contains(action_substr, Qt::CaseInsensitive)) {
                return act;
            }
        }
    }
    return nullptr;
}

}  // namespace

class NavigationUiTest final : public QObject {
    Q_OBJECT

private slots:
    void multiFileGotoDefinitionBackStackAndLiveBuffers() {
        TempScriptWorkspace ws;
        const auto deep_path = ws.write(
            "sub/math.avsi",
            "# Boosts luma gamma curve with smooth toe\n"
            "global g_gamma = 1.15\n"
            "function DeepGamma(clip c, float \"gamma\") {\n"
            "    return c\n"
            "}\n");
        const auto helpers_path = ws.write(
            "helpers.avsi",
            "Import(\"sub/math.avsi\")\n"
            "# Edge-aware micro-contrast sharpener\n"
            "# strength: sharpening intensity (0.0 to 3.0)\n"
            "function MySharp(clip c, float \"strength\") {\n"
            "    return DeepGamma(c, gamma=strength)\n"
            "}\n");
        const auto autoload_path = ws.write(
            "autoload/auto_fx.avsi",
            "# Soft studio bloom glow\n"
            "function AutoBloom(clip c, float \"radius\") {\n"
            "    return c\n"
            "}\n");
        const std::string main_script =
            "Import(\"helpers.avsi\")\n"
            "src = ColorBarsHD(width=640, height=360).ConvertToYUV420()\n"
            "function LocalGrade(clip c) { return c }\n"
            "out = src.Tweak(hue=10.0).MySharp(strength=g_gamma).DeepGamma(gamma=1.1).AutoBloom(radius=2.0)\n"
            "LocalGrade(out)\n";
        const auto main_path = ws.write("main.avs", main_script);

        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        auto cfg = win.settings();
        cfg.paths.autoload_dirs = {ws.root / "autoload"};
        win.applySettings(cfg, /*persist=*/false);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Edit menu exposes Go to Definition (F12) and Navigate Back (Ctrl+Alt+Left)
        QAction* act_goto = findMenuAction(win.menuBar(), "Edit", "Go to");
        QAction* act_back = findMenuAction(win.menuBar(), "Edit", "Navigate");
        QVERIFY(act_goto != nullptr);
        QVERIFY(act_back != nullptr);
        QCOMPARE(act_goto->shortcut(), QKeySequence(Qt::Key_F12));
        QCOMPARE(act_back->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Left));

        win.openScriptFile(main_path);
        QApplication::processEvents();
        const int main_tab_idx = win.tabManager()->activeIndex();
        QCOMPARE(win.tabManager()->activeTab()->title, QStringLiteral("main.avs"));

        // 1. Local function via Edit -> Go to Definition (F12) -> line 3, col 10 -> Navigate Back
        win.editorPane()->gotoLineColumn(5, 3);
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 5);
        act_goto->trigger();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 3);
        QCOMPARE(win.editorPane()->editor()->currentColumn1Based(), 10);
        QCOMPARE(win.navigationBackDepth(), std::size_t{1});

        act_back->trigger();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 5);
        QCOMPARE(win.navigationBackDepth(), std::size_t{0});

        // 2. Local variable F12 -> line 2, col 1
        const auto src_off = main_script.find("src.Tweak") + 1;
        win.gotoDefinitionAt(src_off);
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 2);
        QCOMPARE(win.editorPane()->editor()->currentColumn1Based(), 1);
        win.navigateBack();

        // 3. Import("helpers.avsi") string literal opens helpers.avsi in a new tab
        const int tabs_before = win.tabManager()->count();
        win.gotoDefinitionAt(main_script.find("helpers.avsi") + 2);
        QCOMPARE(win.tabManager()->count(), tabs_before + 1);
        QVERIFY(std::filesystem::equivalent(win.tabManager()->activeTab()->file_path, helpers_path));
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 1);
        const int helpers_tab_idx = win.tabManager()->activeIndex();

        // Navigate Back returns cleanly to main.avs
        win.navigateBack();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);

        // 4. Imported function MySharp reuses already-open helpers.avsi tab (no duplicates!)
        win.gotoDefinitionAt(main_script.find("MySharp") + 2);
        QCOMPARE(win.tabManager()->count(), tabs_before + 1);
        QCOMPARE(win.tabManager()->activeIndex(), helpers_tab_idx);
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 4);
        QCOMPARE(win.editorPane()->editor()->currentColumn1Based(), 10);

        // 5. Unsaved in-memory edit in helpers.avsi resolves live from main.avs!
        const QString edited_helpers =
            win.editorPane()->text() +
            QStringLiteral("\n# Brand new unsaved helper\nfunction UnsavedLiveFx(clip c) { return c }\n");
        win.editorPane()->setText(edited_helpers);
        win.tabManager()->activeTab()->script_text = edited_helpers;

        win.navigateBack();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);
        const std::string with_live = main_script + "UnsavedLiveFx(out)\n";
        win.editorPane()->setText(QString::fromUtf8(with_live));
        win.gotoDefinitionAt(with_live.find("UnsavedLiveFx") + 3);
        QCOMPARE(win.tabManager()->activeIndex(), helpers_tab_idx);
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 9);
        QCOMPARE(win.editorPane()->editor()->currentColumn1Based(), 10);

        win.navigateBack();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);

        // 6. Multi-hop transitive Import() function DeepGamma opens sub/math.avsi:3:10
        win.gotoDefinitionAt(with_live.find("DeepGamma") + 2);
        QVERIFY(std::filesystem::equivalent(win.tabManager()->activeTab()->file_path, deep_path));
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 3);
        QCOMPARE(win.editorPane()->editor()->currentColumn1Based(), 10);
        const int deep_tab_idx = win.tabManager()->activeIndex();
        const int count_with_deep = win.tabManager()->count();

        win.navigateBack();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);

        // 7. Imported global variable g_gamma reuses sub/math.avsi tab at line 2, col 8
        win.gotoDefinitionAt(with_live.find("g_gamma") + 2);
        QCOMPARE(win.tabManager()->count(), count_with_deep);
        QCOMPARE(win.tabManager()->activeIndex(), deep_tab_idx);
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 2);
        QCOMPARE(win.editorPane()->editor()->currentColumn1Based(), 8);

        win.navigateBack();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);

        // 8. Autoload .avsi function AutoBloom opens autoload/auto_fx.avsi:2:10
        win.gotoDefinitionAt(with_live.find("AutoBloom") + 2);
        QVERIFY(
            std::filesystem::equivalent(win.tabManager()->activeTab()->file_path, autoload_path));
        QCOMPARE(win.editorPane()->editor()->currentLine1Based(), 2);
        QCOMPARE(win.editorPane()->editor()->currentColumn1Based(), 10);

        win.navigateBack();
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);

        // 9. Ctrl+Hover link underline indicator toggles cleanly
        emit win.editorPane()->editor()->ctrlHoverMoved(with_live.find("MySharp") + 2);
        QVERIFY(win.editorPane()->editor()->hasLinkIndicator());
        emit win.editorPane()->editor()->ctrlHoverMoved(with_live.find("Tweak") + 2);
        QVERIFY(!win.editorPane()->editor()->hasLinkIndicator());

        // 10. F12 on built-in filter Tweak shows hover documentation card gracefully
        win.gotoDefinitionAt(with_live.find("Tweak") + 2);
        QCOMPARE(win.tabManager()->activeIndex(), main_tab_idx);
        QVERIFY(win.editorPane()->hoverTooltip()->isVisible());
        QCOMPARE(win.editorPane()->hoverTooltip()->badgeText(), QStringLiteral("Internal"));
        QVERIFY(win.editorPane()->hoverTooltip()->signaturePlainText().contains("Tweak"));
        win.editorPane()->hidePopups();
        QVERIFY(!win.editorPane()->hoverTooltip()->isVisible());
    }

    void hoverDocumentationTooltipsAndVisualScreenshots() {
        TempScriptWorkspace ws;
        (void)ws.write(
            "helpers.avsi",
            "# Edge-aware micro-contrast sharpener\n"
            "# strength: sharpening intensity (0.0 to 3.0)\n"
            "function MySharp(clip c, float \"strength\", int \"radius\") {\n"
            "    return c\n"
            "}\n");
        const std::string main_script =
            "Import(\"helpers.avsi\")\n"
            "src = ColorBarsHD(width=640, height=360)\n"
            "out = src.Tweak(hue=10.0, sat=1.15).MySharp(strength=1.4, radius=2)\n";
        const auto main_path = ws.write("main.avs", main_script);

        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Wait briefly for initial catalog population so Tweak has full typed params
        QTRY_VERIFY_WITH_TIMEOUT(win.autocompleteEngine().findSignature("Tweak").has_value(), 5000);

        win.openScriptFile(main_path);
        QApplication::processEvents();

        auto* tip = win.editorPane()->hoverTooltip();

        // 1. Built-in internal filter hover (Tweak) — Dark & Light shots
        QVERIFY(win.editorPane()->triggerHoverAtOffset(main_script.find("Tweak") + 2));
        QVERIFY(tip->isVisible());
        QCOMPARE(tip->badgeText(), QStringLiteral("Internal"));
        QVERIFY(tip->signaturePlainText().contains("Tweak("));
        QVERIFY(!tip->summaryText().isEmpty());
        QVERIFY(tip->paramsPlainText().contains("hue"));
        QVERIFY(tip->paramsPlainText().contains("-180 .. 180"));
        saveCardShot(tip, QStringLiteral("hover_tweak_dark.png"));

        win.applyTheme(AppTheme::Light);
        QVERIFY(win.editorPane()->triggerHoverAtOffset(main_script.find("Tweak") + 2));
        saveCardShot(tip, QStringLiteral("hover_tweak_light.png"));
        win.applyTheme(AppTheme::Dark);

        // 2. Imported .avsi function hover (MySharp) — Dark & Light shots
        QVERIFY(win.editorPane()->triggerHoverAtOffset(main_script.find("MySharp") + 2));
        QVERIFY(tip->isVisible());
        QCOMPARE(tip->badgeText(), QStringLiteral("Imported .avsi"));
        QVERIFY(tip->signaturePlainText().contains("MySharp("));
        QVERIFY(tip->summaryText().contains("Edge-aware micro-contrast sharpener"));
        QVERIFY(tip->footerText().contains("helpers.avsi:3"));
        QVERIFY(tip->footerText().contains("F12 / Ctrl+Click"));
        saveCardShot(tip, QStringLiteral("hover_avsi_dark.png"));

        win.applyTheme(AppTheme::Light);
        QVERIFY(win.editorPane()->triggerHoverAtOffset(main_script.find("MySharp") + 2));
        saveCardShot(tip, QStringLiteral("hover_avsi_light.png"));
        win.applyTheme(AppTheme::Dark);

        // 3. Import("helpers.avsi") path hover
        QVERIFY(win.editorPane()->triggerHoverAtOffset(main_script.find("helpers.avsi") + 3));
        QCOMPARE(tip->badgeText(), QStringLiteral("Import"));
        QVERIFY(tip->summaryText().contains("MySharp"));
        QVERIFY(tip->footerText().contains("F12 / Ctrl+Click to open"));

        // 4. Local variable hover
        QVERIFY(win.editorPane()->triggerHoverAtOffset(main_script.find("src.Tweak") + 1));
        QCOMPARE(tip->badgeText(), QStringLiteral("Local Var"));
        QVERIFY(tip->signaturePlainText().contains("src : clip"));
        QVERIFY(tip->footerText().contains("Defined on line 2"));

        // 5. Diagnostic error hover on squiggled line — Dark shot
        win.editorPane()->setErrorSquiggle(
            3, 11, QStringLiteral("Line 3: Tweak: hue must be between -180.0 and 180.0"));
        QVERIFY(win.editorPane()->triggerHoverAtOffset(main_script.find("Tweak") + 2));
        QCOMPARE(tip->badgeText(), QStringLiteral("Error"));
        QVERIFY(tip->summaryText().contains("hue must be between"));
        saveCardShot(tip, QStringLiteral("hover_error_dark.png"));

        win.editorPane()->clearErrorSquiggle();
        win.editorPane()->hidePopups();
        QVERIFY(!tip->isVisible());
    }

    void externalFileModificationsSeamlessAutoRefreshAndConflictBar() {
        TempScriptWorkspace ws;
        const auto helper_path = ws.write(
            "helper.avsi",
            "function MakeFrame(int w, int h) {\n"
            "    return BlankClip(length=60, width=w, height=h, pixel_type=\"YV12\", color=$204060)\n"
            "}\n");
        const auto main_path = ws.write(
            "main.avs",
            "Import(\"helper.avsi\")\n"
            "MakeFrame(320, 240)\n");
        const auto second_path = ws.write(
            "second.avs",
            "BlankClip(length=60, width=256, height=144)\n");

        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;
        MainWindow win(opts);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Close default Demo tab so Tab 0 is main.avs and Tab 1 is second.avs
        win.registeredAction(engine::ActionId::FileCloseTab)->trigger();
        win.openScriptFile(main_path);
        win.openScriptFile(second_path);
        QCOMPARE(win.tabManager()->count(), 2);
        win.selectTab(0);

        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->tabAt(0)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(0)->clip_info->width == 320 &&
                                     win.tabManager()->tabAt(0)->last_frame != nullptr &&
                                     win.tabManager()->tabAt(1)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(1)->clip_info->width == 256,
                                 8000);

        // Jump to frame 15 and focus VideoViewport — external refresh must preserve both!
        win.previewPane()->jumpToFrame(15);
        QTRY_COMPARE_WITH_TIMEOUT(win.previewPane()->timeline()->currentFrame(), 15, 4000);
        win.previewPane()->focusPreview();
        QApplication::processEvents();
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());
        QTest::qWait(80);  // allow watcher thread to arm directory handle

        // 1. Direct overwrite on clean active tab -> seamless text + slider + video refresh
        const std::string v2 =
            "Import(\"helper.avsi\")\n"
            "MakeFrame(480, 270)\n"
            "Tweak(hue=[<\"ExtHue\", -90.0, 90.0, 12.0 % 1.0>])\n";
        (void)ws.write("main.avs", v2);
        QTRY_VERIFY_WITH_TIMEOUT(win.editorPane()->text().contains("MakeFrame(480, 270)") &&
                                     win.tabManager()->tabAt(0)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(0)->clip_info->width == 480,
                                 4000);
        QVERIFY(!win.tabManager()->tabAt(0)->dirty);
        QVERIFY(!win.editorPane()->externalChangeBar()->isVisible());
        QCOMPARE(win.tabManager()->tabAt(0)->current_frame, 15);
        QVERIFY(win.previewPane()->viewport()->hasPreviewFocus());

#ifdef _WIN32
        // 2. Atomic temp-file rename (MoveFileExW MOVEFILE_REPLACE_EXISTING)
        const std::string v3 =
            "Import(\"helper.avsi\")\n"
            "MakeFrame(640, 360)\n";
        const auto tmp_stage = ws.write("main.avs.tmp", v3);
        QVERIFY(MoveFileExW(tmp_stage.c_str(), main_path.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE);
        QTRY_VERIFY_WITH_TIMEOUT(win.editorPane()->text().contains("MakeFrame(640, 360)") &&
                                     win.tabManager()->tabAt(0)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(0)->clip_info->width == 640,
                                 4000);
#endif

        // 3. External edit to imported helper.avsi automatically recompiles main.avs!
        (void)ws.write(
            "helper.avsi",
            "function MakeFrame(int w, int h) {\n"
            "    return BlankClip(length=60, width=512, height=288, pixel_type=\"YV12\", color=$406020)\n"
            "}\n");
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->tabAt(0)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(0)->clip_info->width == 512,
                                 4000);

        // 4. Inactive background tab (second.avs) refreshes silently without switching tabs
        (void)ws.write("second.avs", "BlankClip(length=60, width=400, height=224)\n");
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->tabAt(1)->script_text.contains("width=400") &&
                                     win.tabManager()->tabAt(1)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(1)->clip_info->width == 400,
                                 4000);
        QCOMPARE(win.tabManager()->activeIndex(), 0);

        // 5. Dirty tab protection: external modification shows inline ExternalChangeBar without
        //    clobbering unsaved edits; Dismiss keeps edits, Reload from Disk loads disk text
        win.editorPane()->focusEditor();
        QApplication::processEvents();
        win.editorPane()->insertTextAtCursor(QStringLiteral("# unsaved local edit\n"));
        QApplication::processEvents();
        QVERIFY(win.tabManager()->tabAt(0)->dirty);

        (void)ws.write("main.avs", "BlankClip(length=60, width=384, height=216)\n");
        QTRY_VERIFY_WITH_TIMEOUT(win.editorPane()->externalChangeBar()->isVisible(), 4000);
        QVERIFY(win.editorPane()->externalChangeBar()->isConflict());
        QVERIFY(win.editorPane()->text().contains("# unsaved local edit"));

        win.editorPane()->externalChangeBar()->dismissButton()->click();
        QApplication::processEvents();
        QVERIFY(!win.editorPane()->externalChangeBar()->isVisible());
        QVERIFY(win.editorPane()->text().contains("# unsaved local edit"));

        (void)ws.write("main.avs", "BlankClip(length=60, width=368, height=208)\n");
        QTRY_VERIFY_WITH_TIMEOUT(win.editorPane()->externalChangeBar()->isVisible(), 4000);
        win.editorPane()->externalChangeBar()->reloadButton()->click();
        QTRY_VERIFY_WITH_TIMEOUT(!win.editorPane()->externalChangeBar()->isVisible() &&
                                     !win.tabManager()->tabAt(0)->dirty &&
                                     win.editorPane()->text().contains("width=368") &&
                                     win.tabManager()->tabAt(0)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(0)->clip_info->width == 368,
                                 4000);

        // 6. Disabling auto_reload_external_changes prompts via inline bar even for clean tabs
        auto cfg = win.settings();
        cfg.editor.auto_reload_external_changes = false;
        win.applySettings(cfg, /*persist=*/false);
        (void)ws.write("main.avs", "BlankClip(length=60, width=336, height=192)\n");
        QTRY_VERIFY_WITH_TIMEOUT(win.editorPane()->externalChangeBar()->isVisible(), 4000);
        QVERIFY(!win.editorPane()->externalChangeBar()->isConflict());
        QVERIFY(win.editorPane()->text().contains("width=368"));

        win.editorPane()->externalChangeBar()->reloadButton()->click();
        QTRY_VERIFY_WITH_TIMEOUT(!win.editorPane()->externalChangeBar()->isVisible() &&
                                     win.editorPane()->text().contains("width=336") &&
                                     win.tabManager()->tabAt(0)->clip_info.has_value() &&
                                     win.tabManager()->tabAt(0)->clip_info->width == 336,
                                 4000);
    }
};

}  // namespace avsprism::ui

QTEST_MAIN(avsprism::ui::NavigationUiTest)
#include "ui_navigation_test.moc"
