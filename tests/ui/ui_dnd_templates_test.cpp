#include "ui/MainWindow.h"
#include "ui/editor/ScintillaDropTarget.h"
#include "ui/panels/ExtensionTemplatesDialog.h"
#include "ui/panels/SettingsDialog.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QTest>
#include <QTimer>
#include <QUrl>

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>

#ifdef _WIN32
#include <ole2.h>
#include <shlobj.h>
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

void saveWidgetShot(QWidget* w, const QString& filename) {
    const QString dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
    if (dir.isEmpty() || w == nullptr) {
        return;
    }
    QDir().mkpath(dir);
    QApplication::processEvents();
    QTest::qWait(100);
    (void)w->grab().save(dir + QLatin1Char('/') + filename, "PNG");
}

void sendFileDrop(QWidget* target, const QStringList& paths, const QPointF& local_pos) {
    QMimeData mime;
    QList<QUrl> urls;
    for (const QString& p : paths) {
        urls.push_back(QUrl::fromLocalFile(p));
    }
    mime.setUrls(urls);

    QDragEnterEvent enter(local_pos.toPoint(), Qt::CopyAction, &mime, Qt::LeftButton,
                          Qt::NoModifier);
    QCoreApplication::sendEvent(target, &enter);
    QVERIFY2(enter.isAccepted(), "Target widget must accept local file dragEnterEvent");

    QDropEvent drop(local_pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &drop);
    QVERIFY2(drop.isAccepted(), "Target widget must accept local file dropEvent");
}

#ifdef _WIN32
// Minimal Win32 IDataObject carrying a real CF_HDROP payload to exercise ScintillaDropTarget.
class TestHdropDataObject final : public IDataObject {
public:
    explicit TestHdropDataObject(std::vector<std::wstring> files) : files_(std::move(files)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (ppv == nullptr) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDataObject)) {
            *ppv = static_cast<IDataObject*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = --ref_;
        if (n == 0) delete this;
        return n;
    }

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* fmt) override {
        if (fmt != nullptr && fmt->cfFormat == CF_HDROP && (fmt->tymed & TYMED_HGLOBAL) != 0) {
            return S_OK;
        }
        return DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* fmt, STGMEDIUM* med) override {
        if (QueryGetData(fmt) != S_OK || med == nullptr) {
            return DV_E_FORMATETC;
        }
        std::size_t chars = 1;  // double null terminator
        for (const auto& f : files_) {
            chars += f.size() + 1;
        }
        const std::size_t bytes = sizeof(DROPFILES) + chars * sizeof(wchar_t);
        HGLOBAL hg = GlobalAlloc(GHND, bytes);
        if (hg == nullptr) {
            return E_OUTOFMEMORY;
        }
        auto* df = static_cast<DROPFILES*>(GlobalLock(hg));
        df->pFiles = sizeof(DROPFILES);
        df->fWide = TRUE;
        auto* dst = reinterpret_cast<wchar_t*>(reinterpret_cast<char*>(df) + sizeof(DROPFILES));
        for (const auto& f : files_) {
            std::memcpy(dst, f.c_str(), (f.size() + 1) * sizeof(wchar_t));
            dst += f.size() + 1;
        }
        *dst = L'\0';
        GlobalUnlock(hg);

        med->tymed = TYMED_HGLOBAL;
        med->hGlobal = hg;
        med->pUnkForRelease = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD, IEnumFORMATETC**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override {
        return OLE_E_ADVISENOTSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override {
        return OLE_E_ADVISENOTSUPPORTED;
    }

private:
    ULONG ref_ = 1;
    std::vector<std::wstring> files_;
};
#endif

}  // namespace

class DndTemplatesUiTest final : public QObject {
    Q_OBJECT

private slots:
    void extensionTemplatesDialogAndSettingsLink() {
        ThemeManager::apply(*qApp, AppTheme::Dark);
        ExtensionTemplatesDialog dlg(engine::ExtensionTemplateSet::defaults(), AppTheme::Dark);
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));

        // Verify AvsPmod defaults are populated and mkv is preselected with live preview
        QVERIFY(dlg.extensionList()->count() >= 20);
        QVERIFY(dlg.templateEditor()->toPlainText().contains(QStringLiteral("DirectShowSource(***)")));
        QVERIFY(dlg.templateEditor()->toPlainText().contains(QStringLiteral("LWLibavVideoSource(***)")));
        QVERIFY(dlg.previewLabel()->text().contains(
            QStringLiteral("DirectShowSource(\"C:\\Videos\\sample.mkv\")")));

        saveWidgetShot(&dlg, QStringLiteral("ext_templates_dark.png"));

        ThemeManager::apply(*qApp, AppTheme::Light);
        dlg.applyTheme(AppTheme::Light);
        QTest::qWait(80);
        saveWidgetShot(&dlg, QStringLiteral("ext_templates_light.png"));

        ThemeManager::apply(*qApp, AppTheme::Dark);
        dlg.applyTheme(AppTheme::Dark);

        // Live edit updates underlying template set and preview immediately
        dlg.templateEditor()->setPlainText(QStringLiteral("FFVideoSource([***])"));
        QApplication::processEvents();
        QCOMPARE(QString::fromStdString(dlg.templates().findForExtension("mkv")->tmpl),
                 QStringLiteral("FFVideoSource([***])"));
        QVERIFY(dlg.previewLabel()->text().contains(QStringLiteral("FFVideoSource(\"sample.mkv\")")));

        // Empty insert shows fixed-height status note without shifting dialog height
        const int h_before = dlg.height();
        dlg.newExtensionEdit()->clear();
        dlg.addButton()->click();
        QApplication::processEvents();
        QVERIFY(dlg.statusLabel()->isVisible());
        QCOMPARE(dlg.height(), h_before);

        // Insert normalized new extension, verify selection, then delete and restore defaults
        dlg.newExtensionEdit()->setText(QStringLiteral(".HEVC"));
        dlg.addButton()->click();
        QApplication::processEvents();
        QVERIFY(dlg.templates().findForExtension("hevc") != nullptr);
        QVERIFY(dlg.previewLabel()->text().contains(QStringLiteral("sample.hevc")));

        dlg.deleteButton()->click();
        QApplication::processEvents();
        QVERIFY(dlg.templates().findForExtension("hevc") == nullptr);

        dlg.restoreDefaultsButton()->click();
        QApplication::processEvents();
        QVERIFY(!dlg.templates().customized);
        QVERIFY(dlg.templateEditor()->toPlainText().contains(QStringLiteral("DirectShowSource(***)")));
        dlg.close();

        // SettingsDialog -> Editor page exposes Extension Templates button and count summary
        SettingsDialog sdlg(engine::AppSettings{}, AppTheme::Dark, SettingsPage::Editor);
        sdlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&sdlg));
        QVERIFY(sdlg.extensionTemplatesButton() != nullptr);
        QVERIFY(sdlg.extensionTemplatesSummaryLabel()->text().contains(
            QStringLiteral("extension templates configured")));
        saveWidgetShot(&sdlg, QStringLiteral("settings_editor_ext_templates.png"));
        sdlg.close();
    }

    void dragAndDropEmptyStateMainWindowAndVideoCanvas() {
        const auto dir = std::filesystem::temp_directory_path() / "avsprism_ui_dnd_workspace_test";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);

        const auto mkv_path = dir / "clip.mkv";
        const auto avi_path = dir / "raw.avi";
        const auto png_path = dir / "still.png";
        const auto dgi_path = dir / "shot.dgi";
        const auto avs_path = dir / "existing.avs";
        for (const auto& p : {mkv_path, avi_path, png_path, dgi_path}) {
            std::ofstream(p) << "stub";
        }
        std::ofstream(avs_path) << "BlankClip(length=40, width=640, height=360)\n";

        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;
        MainWindow win(opts);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Close default tab to enter Empty State
        QTest::keyClick(&win, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(win.isEmptyState(), 3000);

        // Verify EmptyStateWidget drag-hover highlight and screenshot
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(QString::fromStdWString(mkv_path.wstring()))});
            QDragEnterEvent enter(QPoint(100, 100), Qt::CopyAction, &mime, Qt::LeftButton,
                                  Qt::NoModifier);
            QCoreApplication::sendEvent(win.emptyStateWidget(), &enter);
            QVERIFY(enter.isAccepted());
            QVERIFY(win.emptyStateWidget()->isDragHovered());
            saveWidgetShot(&win, QStringLiteral("empty_state_drag_hover_dark.png"));

            QDragLeaveEvent leave;
            QCoreApplication::sendEvent(win.emptyStateWidget(), &leave);
            QVERIFY(!win.emptyStateWidget()->isDragHovered());
        }

        // 1. Drop .mkv onto EmptyStateWidget -> exits empty state & wraps with mkv template
        sendFileDrop(win.emptyStateWidget(), {QString::fromStdWString(mkv_path.wstring())},
                     QPointF(120, 120));
        QVERIFY(!win.isEmptyState());
        QCOMPARE(win.tabManager()->count(), 1);
        QCOMPARE(win.tabManager()->activeTab()->title, QStringLiteral("clip.mkv.avs"));
        QVERIFY(win.editorPane()->text().contains(
            QStringLiteral("DirectShowSource(\"%1\")")
                .arg(QString::fromStdWString(mkv_path.wstring()))));
        QVERIFY(win.editorPane()->text().contains(QStringLiteral("#v=LWLibavVideoSource(")));

        // 2. Drop .dgi directly onto NativeD3DCanvas -> opens new tab wrapped with DGSource
        QWidget* canvas = win.previewPane()->viewport()->canvasWidget();
        QVERIFY(canvas != nullptr);
        sendFileDrop(canvas, {QString::fromStdWString(dgi_path.wstring())}, QPointF(80, 80));
        QCOMPARE(win.tabManager()->count(), 2);
        QCOMPARE(win.tabManager()->activeTab()->title, QStringLiteral("shot.dgi.avs"));
        QVERIFY(win.editorPane()->text().contains(
            QStringLiteral("DGSource(\"%1\")").arg(QString::fromStdWString(dgi_path.wstring()))));

        // 3. Drop multiple media files (.avi + .png) onto MainWindow -> opens 2 wrapped tabs
        sendFileDrop(&win,
                     {QString::fromStdWString(avi_path.wstring()),
                      QString::fromStdWString(png_path.wstring())},
                     QPointF(20, 20));
        QCOMPARE(win.tabManager()->count(), 4);
        QVERIFY(win.tabManager()->tabAt(2)->script_text.contains(QStringLiteral("AVISource(")));
        QVERIFY(win.tabManager()->tabAt(3)->script_text.contains(QStringLiteral("ImageSource(")));

        // 4. Drop .avs onto MainWindow -> opens actual script content (not Import)
        sendFileDrop(&win, {QString::fromStdWString(avs_path.wstring())}, QPointF(20, 20));
        QCOMPARE(win.tabManager()->count(), 5);
        QCOMPARE(win.tabManager()->activeTab()->title, QStringLiteral("existing.avs"));
        QVERIFY(win.editorPane()->text().contains(QStringLiteral("BlankClip(length=40")));
        QVERIFY(!win.editorPane()->text().contains(QStringLiteral("Import(")));

        win.close();
        std::filesystem::remove_all(dir);
    }

    void dragAndDropEmptyEditorCodeEditorAndWin32OleTarget() {
        const auto dir = std::filesystem::temp_directory_path() / "avsprism_ui_dnd_editor_test";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);

        const auto d2v_path = dir / "Movie.d2v";
        const auto mp2_path = dir / "Movie Tc0 L2 2ch 48 192.mp2";
        const auto mp4_path = dir / "trailer.mp4";
        const auto avi_path = dir / "inline.avi";
        const auto helper_avs = dir / "helper.avs";
        const auto host_avs = dir / "host.avs";
        for (const auto& p : {d2v_path, mp2_path, mp4_path, avi_path}) {
            std::ofstream(p) << "stub";
        }
        std::ofstream(helper_avs, std::ios::binary)
            << "function HelperFunc(clip c) { return c }\n";
        std::ofstream(host_avs, std::ios::binary) << "# Host Script\n";

        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;
        MainWindow win(opts);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Verify Tools -> Extension-Based Templates... and Edit -> Insert Source... menu entries
        bool has_templates_menu = false;
        bool has_insert_src_menu = false;
        for (QAction* top : win.menuBar()->actions()) {
            if (!top->menu()) continue;
            for (QAction* sub : top->menu()->actions()) {
                const QString clean = sub->text().remove(QLatin1Char('&'));
                if (clean.startsWith(QStringLiteral("Extension-Based Templates"))) {
                    has_templates_menu = true;
                } else if (clean.startsWith(QStringLiteral("Insert Source"))) {
                    has_insert_src_menu = true;
                }
            }
        }
        QVERIFY2(has_templates_menu, "Tools menu must expose Extension-Based Templates...");
        QVERIFY2(has_insert_src_menu, "Edit menu must expose Insert Source...");

        // Customize d2v template to use AvsPmod's >*Tc*.mp2< companion glob search
        auto s = win.settings();
        QVERIFY(s.extension_templates.setTemplate(
            "d2v", "v = MPEG2Source(***)\na = NicMPASource(>*Tc*.mp2<)\nAudioDub(v, a)"));
        QVERIFY(s.extension_templates.setTemplate("mp4", "LWLibavVideoSource([***])"));
        win.applySettings(s, /*persist=*/false);

        // 1. Drop .d2v onto an EMPTY code editor -> wraps with MPEG2Source + matched .mp2
        auto* sci = win.editorPane()->editor();
        const std::string initial_text = sci->utf8Text();
        sci->replaceByteRange(0, initial_text.size(), "");
        QVERIFY(sci->text().isEmpty());

        sendFileDrop(sci, {QString::fromStdWString(d2v_path.wstring())}, QPointF(24, 24));
        const QString after_d2v = sci->text();
        QVERIFY(after_d2v.contains(
            QStringLiteral("MPEG2Source(\"%1\")").arg(QString::fromStdWString(d2v_path.wstring()))));
        QVERIFY(after_d2v.contains(
            QStringLiteral("NicMPASource(\"%1\")").arg(QString::fromStdWString(mp2_path.wstring()))));

        // Ctrl+Z cleanly undoes the dropped template
        sci->undo();
        QVERIFY(sci->text().isEmpty());

        // 2. Open a saved .avs script and drop .mp4 & .avs onto NON-EMPTY code editor
        win.openScriptFile(host_avs);
        QCOMPARE(win.tabManager()->activeTab()->title, QStringLiteral("host.avs"));
        QCOMPARE(sci->text(), QStringLiteral("# Host Script\n"));

        // Drop .mp4 -> uses relative [***] against host.avs directory!
        win.handleDroppedFiles({QString::fromStdWString(mp4_path.wstring())},
                               FileDropTarget::Editor, sci->utf8Text().size());
        QVERIFY(sci->text().contains(QStringLiteral("# Host Script\n")));
        QVERIFY(sci->text().contains(QStringLiteral("LWLibavVideoSource(\"trailer.mp4\")")));

        // Drop .avs onto non-empty code editor -> wraps with avs template Import(...)
        win.handleDroppedFiles({QString::fromStdWString(helper_avs.wstring())},
                               FileDropTarget::Editor, sci->utf8Text().size());
        QVERIFY(sci->text().contains(
            QStringLiteral("Import(\"%1\")").arg(QString::fromStdWString(helper_avs.wstring()))));

        // 3. Inline drop after "v = " inserts inline without forcing a newline
        const std::string cur = sci->utf8Text();
        sci->replaceByteRange(0, cur.size(), "v = ", 4);
        win.handleDroppedFiles({QString::fromStdWString(avi_path.wstring())},
                               FileDropTarget::Editor, 4);
        QCOMPARE(sci->text(), QStringLiteral("v = AVISource(\"%1\")")
                                  .arg(QString::fromStdWString(avi_path.wstring())));

#ifdef _WIN32
        // 4. Verify native Scintilla HWND has OLE IDropTarget registered and handles real CF_HDROP
        auto* sci_hwnd = static_cast<HWND>(sci->nativeScintillaHwnd());
        QVERIFY(sci_hwnd != nullptr);

        QStringList ole_received;
        auto* probe_target = new ScintillaDropTarget(
            sci_hwnd, [&](const QStringList& paths, std::size_t) { ole_received = paths; });
        const HRESULT reg_hr = RegisterDragDrop(sci_hwnd, probe_target);
        QCOMPARE(reg_hr, DRAGDROP_E_ALREADYREGISTERED);

        // Directly drive DragEnter / DragOver / Drop with a genuine CF_HDROP IDataObject
        auto* data_obj = new TestHdropDataObject({avi_path.wstring()});
        DWORD effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
        RECT rc{};
        GetWindowRect(sci_hwnd, &rc);
        POINTL pt{rc.left + 20, rc.top + 20};
        QCOMPARE(probe_target->DragEnter(data_obj, MK_LBUTTON, pt, &effect), S_OK);
        QCOMPARE(effect, static_cast<DWORD>(DROPEFFECT_COPY));
        QCOMPARE(probe_target->DragOver(MK_LBUTTON, pt, &effect), S_OK);
        QCOMPARE(effect, static_cast<DWORD>(DROPEFFECT_COPY));
        QCOMPARE(probe_target->Drop(data_obj, MK_LBUTTON, pt, &effect), S_OK);
        QCOMPARE(effect, static_cast<DWORD>(DROPEFFECT_COPY));
        QCOMPARE(ole_received.size(), 1);
        QCOMPARE(QDir::cleanPath(ole_received.front()),
                 QDir::cleanPath(QString::fromStdWString(avi_path.wstring())));

        data_obj->Release();
        probe_target->detach();
        probe_target->Release();
#endif

        win.close();
        std::filesystem::remove_all(dir);
    }

    void extensionTemplatesPersistenceMultiWindowAndUpdateFlush() {
        const auto dir =
            std::filesystem::temp_directory_path() / "avsprism_ui_settings_persistence_test";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        const auto settings_path = dir / "settings.ini";
        const auto session_path = dir / "session.json";

        MainWindowOptions opts;
        opts.enable_session_persistence = true;
        opts.quit_app_on_update_restart = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;
        opts.settings_path_override = settings_path;
        opts.session_path_override = session_path;

        // 1. Multi-window close safety: win1 saves custom templates & keybinding, then stale win2
        //    closes last after changing zoom -> win1's settings must NOT be clobbered.
        {
            MainWindow win1(opts);
            MainWindow win2(opts);
            win1.show();
            win2.show();
            QVERIFY(QTest::qWaitForWindowExposed(&win1));
            QVERIFY(QTest::qWaitForWindowExposed(&win2));

            engine::AppSettings s1 = win1.settings();
            QVERIFY(s1.extension_templates.setTemplate("mkv", "LWLibavVideoSource(***)"));
            QVERIFY(s1.extension_templates.setTemplate("hevc", "FFVideoSource([***])"));
            s1.keybindings.setBinding(engine::ActionId::FileReload,
                                      {engine::kModNone, engine::vk::F9});
            win1.applySettings(s1, /*persist=*/true);
            win1.close();
            QApplication::processEvents();

            // win2 still holds startup defaults in memory; zoom to 200% and close it last
            win2.previewPane()->viewport()->setZoomPercent(200.0);
            QApplication::processEvents();
            win2.close();
            QApplication::processEvents();
        }

        const auto after_multi = engine::AppSettings::load(settings_path);
        QVERIFY(after_multi.has_value());
        QVERIFY(after_multi->extension_templates.customized);
        QVERIFY(after_multi->extension_templates.findForExtension("mkv") != nullptr);
        QCOMPARE(QString::fromStdString(after_multi->extension_templates.findForExtension("mkv")->tmpl),
                 QStringLiteral("LWLibavVideoSource(***)"));
        QVERIFY(after_multi->extension_templates.findForExtension("hevc") != nullptr);
        QCOMPARE(QString::fromStdString(after_multi->extension_templates.findForExtension("hevc")->tmpl),
                 QStringLiteral("FFVideoSource([***])"));
        QCOMPARE(QString::fromStdString(
                     after_multi->keybindings.displayString(engine::ActionId::FileReload)),
                 QStringLiteral("F9"));
        QVERIFY(std::abs(after_multi->video.last_zoom_percent - 200.0) < 2.0);

        // 2. Cross-window Settings refresh + sub-dialog OK immediate persistence even if outer
        //    SettingsDialog is cancelled.
        MainWindow win3(opts);
        MainWindow win4(opts);
        win3.show();
        win4.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win3));
        QVERIFY(QTest::qWaitForWindowExposed(&win4));
        QVERIFY(win3.settings().extension_templates.findForExtension("mkv") != nullptr);
        QCOMPARE(QString::fromStdString(
                     win3.settings().extension_templates.findForExtension("mkv")->tmpl),
                 QStringLiteral("LWLibavVideoSource(***)"));

        // win3 adds .m4v template after win4 already started
        {
            engine::AppSettings s3 = win3.settings();
            QVERIFY(s3.extension_templates.setTemplate("m4v", "LSMASHVideoSource(***)"));
            win3.applySettings(s3, /*persist=*/true);
        }

        bool saw_m4v_in_win4 = false;
        bool drove_nested_ext_dlg = false;
        QTimer::singleShot(80, &win4, [&]() {
            auto* sdlg = qobject_cast<SettingsDialog*>(QApplication::activeModalWidget());
            if (sdlg == nullptr) {
                return;
            }
            saw_m4v_in_win4 =
                (sdlg->currentSettings().extension_templates.findForExtension("m4v") != nullptr);

            QTimer::singleShot(80, sdlg, [&]() {
                auto* edlg =
                    qobject_cast<ExtensionTemplatesDialog*>(QApplication::activeModalWidget());
                if (edlg != nullptr) {
                    edlg->selectExtension(QStringLiteral("ts"));
                    edlg->templateEditor()->setPlainText(QStringLiteral("LSMASHVideoSource(***)"));
                    QApplication::processEvents();
                    drove_nested_ext_dlg = true;
                    edlg->accept();
                }
                QTimer::singleShot(40, sdlg, &QDialog::reject);
            });
            sdlg->extensionTemplatesButton()->click();
        });
        win4.openSettingsDialog(SettingsPage::Editor);
        QVERIFY(saw_m4v_in_win4);
        QVERIFY(drove_nested_ext_dlg);

        const auto after_subdlg = engine::AppSettings::load(settings_path);
        QVERIFY(after_subdlg.has_value());
        QVERIFY(after_subdlg->extension_templates.findForExtension("ts") != nullptr);
        QCOMPARE(
            QString::fromStdString(after_subdlg->extension_templates.findForExtension("ts")->tmpl),
            QStringLiteral("LSMASHVideoSource(***)"));

        // 3. Pre-update flush persists pending SettingsDialog changes + session.json immediately
        std::error_code ec;
        std::filesystem::remove(session_path, ec);
        bool triggered_update_flush = false;
        QTimer::singleShot(80, &win4, [&]() {
            auto* sdlg = qobject_cast<SettingsDialog*>(QApplication::activeModalWidget());
            if (sdlg == nullptr) {
                return;
            }
            for (QCheckBox* cb : sdlg->findChildren<QCheckBox*>()) {
                if (cb->text().contains(QStringLiteral("Automatically check GitHub Releases"))) {
                    cb->setChecked(false);
                    break;
                }
            }
            triggered_update_flush = true;
            sdlg->triggerUpdateRestartFlushForTest();
        });
        win4.openSettingsDialog(SettingsPage::Updates);
        QVERIFY(triggered_update_flush);
        QVERIFY(win4.isClosingForUpdate());
        QVERIFY(std::filesystem::exists(session_path));

        const auto after_update = engine::AppSettings::load(settings_path);
        QVERIFY(after_update.has_value());
        QVERIFY(!after_update->updates.auto_check_on_startup);
        QVERIFY(after_update->extension_templates.findForExtension("ts") != nullptr);
        QCOMPARE(
            QString::fromStdString(after_update->extension_templates.findForExtension("ts")->tmpl),
            QStringLiteral("LSMASHVideoSource(***)"));

        win4.close();
        win3.close();
        std::filesystem::remove_all(dir);
    }

    void openWithStartupFilesUnicodeDialogAndSubprocess() {
        const auto dir = std::filesystem::temp_directory_path() / "avsprism_ui_open_with_test";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir / L"アニメ素材");

        const auto unicode_mkv = dir / L"アニメ素材" / L"エピソード_01 [10bit].mkv";
        const auto d2v_path = dir / "Movie.d2v";
        const auto mp2_path = dir / "Movie Tc0 L2 2ch 48 192.mp2";
        const auto mp4_path = dir / "relative_clip.mp4";
        const auto existing_avs = dir / "existing.avs";
        for (const auto& p : {unicode_mkv, d2v_path, mp2_path, mp4_path}) {
            std::ofstream(p, std::ios::binary) << "\x1A\x45\xDF\xA3stub";
        }
        std::ofstream(existing_avs, std::ios::binary)
            << "BlankClip(length=60, width=320, height=240)\n";

        const auto settings_path = dir / "settings.ini";
        const auto session_path = dir / "session.avsprism";
        engine::AppSettings custom;
        QVERIFY(custom.extension_templates.setTemplate("mkv", "LWLibavVideoSource(***)"));
        QVERIFY(custom.extension_templates.setTemplate(
            "d2v", "v = MPEG2Source(***)\na = NicMPASource(>*Tc*.mp2<)\nAudioDub(v, a)"));
        QVERIFY(engine::AppSettings::save(settings_path, custom).has_value());

        // 1. Launching MainWindow with startup_files = {unicode_mkv} (simulating Windows "Open with")
        //    must wrap with the custom .mkv template, preserve Unicode path, and NOT open Demo.avs.
        {
            MainWindowOptions opts;
            opts.enable_session_persistence = true;
            opts.initial_theme = AppTheme::Dark;
            opts.theme_override = true;
            opts.settings_path_override = settings_path;
            opts.session_path_override = session_path;
            opts.startup_files = {unicode_mkv};

            MainWindow win(opts);
            win.show();
            QVERIFY(QTest::qWaitForWindowExposed(&win));

            QCOMPARE(win.tabManager()->count(), 1);
            QCOMPARE(win.tabManager()->activeTab()->title,
                     QString::fromStdWString(L"エピソード_01 [10bit].mkv.avs"));
            QVERIFY(win.tabManager()->activeTab()->dirty);
            QCOMPARE(win.editorPane()->text(),
                     QStringLiteral("LWLibavVideoSource(\"%1\")\n")
                         .arg(QString::fromStdWString(unicode_mkv.wstring())));
            win.close();
        }

        // 2. Restored session + startup_files = {existing_avs, d2v_path} deduplicates .avs
        //    and expands .d2v companion >*Tc*.mp2< glob cleanly.
        {
            engine::SessionSnapshot snap;
            snap.dark_theme = true;
            snap.active_tab_index = 0;
            snap.tabs.push_back(engine::SavedTabState{
                .title = "existing.avs",
                .file_path = existing_avs,
                .script_text = "BlankClip(length=60, width=320, height=240)\n",
                .current_frame = 10,
                .dirty = false,
            });
            QVERIFY(engine::SessionStore::save(session_path, snap).has_value());

            MainWindowOptions opts;
            opts.enable_session_persistence = true;
            opts.initial_theme = AppTheme::Dark;
            opts.theme_override = true;
            opts.settings_path_override = settings_path;
            opts.session_path_override = session_path;
            opts.startup_files = {existing_avs, d2v_path};

            MainWindow win(opts);
            win.show();
            QVERIFY(QTest::qWaitForWindowExposed(&win));

            QCOMPARE(win.tabManager()->count(), 2);
            QCOMPARE(win.tabManager()->tabAt(0)->title, QStringLiteral("existing.avs"));
            QCOMPARE(win.tabManager()->activeIndex(), 1);
            QCOMPARE(win.tabManager()->activeTab()->title, QStringLiteral("Movie.d2v.avs"));
            QVERIFY(win.editorPane()->text().contains(
                QStringLiteral("MPEG2Source(\"%1\")")
                    .arg(QString::fromStdWString(d2v_path.wstring()))));
            QVERIFY(win.editorPane()->text().contains(
                QStringLiteral("NicMPASource(\"%1\")")
                    .arg(QString::fromStdWString(mp2_path.wstring()))));

            // 3. Relative path passed to openInputFile resolves to absolute path in template
            const auto rel_mp4 = std::filesystem::relative(mp4_path, std::filesystem::current_path(), ec);
            win.openInputFile((!ec && !rel_mp4.empty()) ? rel_mp4 : mp4_path);
            QCOMPARE(win.tabManager()->count(), 3);
            QVERIFY(win.editorPane()->text().contains(QString::fromStdWString(mp4_path.wstring())));
            win.close();
        }

#ifdef _WIN32
        // 4. Real AvsPrism.exe subprocess launched with Unicode .mkv CLI argument (exact Windows
        //    Explorer "Open with AvsPrism" invocation) expands extension template end-to-end!
        const QString exe_path =
            QCoreApplication::applicationDirPath() + QStringLiteral("/AvsPrism.exe");
        QVERIFY2(QFileInfo::exists(exe_path), "AvsPrism.exe must be built next to test binary");

        const auto fake_local = dir / "isolated_localappdata";
        const auto app_cfg_dir = fake_local / "AvsPrism";
        std::filesystem::create_directories(app_cfg_dir);
        QVERIFY(engine::AppSettings::save(app_cfg_dir / "settings.ini", custom).has_value());

        QProcess proc;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("LOCALAPPDATA"), QString::fromStdWString(fake_local.wstring()));
        proc.setProcessEnvironment(env);
        proc.start(exe_path, {QString::fromStdWString(unicode_mkv.wstring())});
        QVERIFY(proc.waitForStarted(5000));

        struct FindCtx {
            DWORD pid = 0;
            HWND hwnd = nullptr;
        };
        FindCtx ctx{static_cast<DWORD>(proc.processId()), nullptr};
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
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
        QTest::qWait(150);
        PostMessageW(ctx.hwnd, WM_CLOSE, 0, 0);
        QVERIFY2(proc.waitForFinished(6000), "AvsPrism.exe failed to exit cleanly after WM_CLOSE");
        QCOMPARE(proc.exitStatus(), QProcess::NormalExit);
        QCOMPARE(proc.exitCode(), 0);

        const auto saved_session = engine::SessionStore::load(app_cfg_dir / "session.avsprism");
        QVERIFY(saved_session.has_value());
        QCOMPARE(saved_session->tabs.size(), std::size_t{1});
        QCOMPARE(QString::fromUtf8(saved_session->tabs[0].title),
                 QString::fromStdWString(L"エピソード_01 [10bit].mkv.avs"));
        QCOMPARE(QString::fromUtf8(saved_session->tabs[0].script_text),
                 QStringLiteral("LWLibavVideoSource(\"%1\")\n")
                     .arg(QString::fromStdWString(unicode_mkv.wstring())));
#endif

        std::filesystem::remove_all(dir, ec);
    }
};

}  // namespace avsprism::ui

QTEST_MAIN(avsprism::ui::DndTemplatesUiTest)
#include "ui_dnd_templates_test.moc"
