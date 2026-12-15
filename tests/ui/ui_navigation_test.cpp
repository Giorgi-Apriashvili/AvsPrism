#include "ui/MainWindow.h"
#include "ui/editor/HoverTooltipWidget.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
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
};

}  // namespace avsprism::ui

QTEST_MAIN(avsprism::ui::NavigationUiTest)
#include "ui_navigation_test.moc"
