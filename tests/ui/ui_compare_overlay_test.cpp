#include "ui/MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDir>
#include <QGuiApplication>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPixmap>
#include <QScreen>
#include <QSignalSpy>
#include <QTabBar>
#include <QTest>
#include <QToolTip>

#include <cmath>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

void raiseWidget(QWidget* w, int x = 40, int y = 30) {
    if (w == nullptr) return;
    w->move(x, y);
    if (qEnvironmentVariable("AVSPRISM_CAPTURE_DIR").isEmpty()) {
        QVERIFY(QTest::qWaitForWindowExposed(w));
        return;
    }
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

void clearTopMost(QWidget* w) {
#ifdef _WIN32
    if (w != nullptr) {
        if (auto* hwnd = reinterpret_cast<HWND>(w->winId())) {
            SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
#else
    (void)w;
#endif
}

void captureDesktopShot(QWidget* w, const QString& filename) {
    const QString dir = qEnvironmentVariable("AVSPRISM_CAPTURE_DIR");
    if (dir.isEmpty() || w == nullptr) return;
    QDir().mkpath(dir);
    QCursor::setPos(0, 0);
    QToolTip::hideText();
    QApplication::processEvents();
    QTest::qWait(140);
    QScreen* scr = w->screen() ? w->screen() : QGuiApplication::primaryScreen();
    if (scr == nullptr) return;
    const QRect g = w->frameGeometry();
    const QRect sg = scr->geometry();
    const QPixmap px = scr->grabWindow(0, g.x() - sg.x(), g.y() - sg.y(), g.width(), g.height());
    (void)px.save(dir + QLatin1Char('/') + filename, "PNG");
}

QPointF imageToCanvasLogical(VideoViewport* vp, double img_x, double img_y, int img_w, int img_h) {
    QWidget* canvas = vp->canvasWidget();
    const double dpr = canvas->devicePixelRatioF();
    const double phys_w = static_cast<double>(canvas->width()) * dpr;
    const double phys_h = static_cast<double>(canvas->height()) * dpr;
    const double z = static_cast<double>(vp->effectiveZoom());
    const double disp_w = static_cast<double>(img_w) * z;
    const double disp_h = static_cast<double>(img_h) * z;
    const double sx = (phys_w - disp_w) * 0.5 + img_x * z;
    const double sy = (phys_h - disp_h) * 0.5 + img_y * z;
    return QPointF(sx / dpr, sy / dpr);
}

}  // namespace

class CompareOverlayUiTest final : public QObject {
    Q_OBJECT

private slots:
    void splitWipeInteractiveHandlesHudAndScreenshots() {
        MainWindowOptions opts;
        opts.enable_session_persistence = false;
        opts.initial_theme = AppTheme::Dark;
        opts.theme_override = true;

        MainWindow win(opts);
        win.show();
        raiseWidget(&win, 40, 30);

        // Wait for Tab 0 frame
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->activeTab() != nullptr &&
                                     win.tabManager()->activeTab()->last_frame != nullptr,
                                 8000);

        // Set Tab 0 to clean ColorBarsHD
        {
            QSignalSpy frame_spy(win.tabManager(), &TabManager::tabFrameReady);
            const std::string cur = win.editorPane()->utf8Text();
            win.editorPane()->editor()->replaceByteRange(
                0, cur.size(),
                "ColorBarsHD(width=1280, height=720)\nConvertToYUV420(matrix=\"Rec709\")\n");
            win.triggerReload();
            QTRY_VERIFY_WITH_TIMEOUT(frame_spy.count() >= 1 &&
                                         win.tabManager()->activeTab()->last_frame != nullptr,
                                     8000);
        }

        // Open Tab 1 with dramatically hue-shifted bars for unmistakable Split-Wipe visual contrast
        QTest::keyClick(&win, Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(win.tabManager()->count() == 2, 4000);
        {
            QSignalSpy frame_spy(win.tabManager(), &TabManager::tabFrameReady);
            const std::string cur = win.editorPane()->utf8Text();
            win.editorPane()->editor()->replaceByteRange(
                0, cur.size(),
                "ColorBarsHD(width=1280, height=720)\nConvertToYUV420(matrix=\"Rec709\")\n"
                "Tweak(hue=120.0, sat=1.8, bright=-12.0)\n");
            win.triggerReload();
            QTRY_VERIFY_WITH_TIMEOUT(frame_spy.count() >= 1 &&
                                         win.tabManager()->activeTab()->last_frame != nullptr,
                                     8000);
        }

        // Verify Compare top menu & context menu expose Split-Wipe refinement actions
        QAction* act_split_wipe = nullptr;
        bool has_orient_menu = false;
        bool has_swap_menu = false;
        bool has_center_menu = false;
        for (QAction* top : win.menuBar()->actions()) {
            if (top->menu() && top->text().remove(QLatin1Char('&')) == QStringLiteral("Compare")) {
                for (QAction* sub : top->menu()->actions()) {
                    const QString t = sub->text().remove(QLatin1Char('&'));
                    if (t == QStringLiteral("Split Wipe")) act_split_wipe = sub;
                    if (t.contains(QStringLiteral("Vertical / Horizontal"))) has_orient_menu = true;
                    if (t.contains(QStringLiteral("Swap Compare"))) has_swap_menu = true;
                    if (t.contains(QStringLiteral("Center Split Wipe"))) has_center_menu = true;
                }
            }
        }
        QVERIFY(act_split_wipe != nullptr);
        QVERIFY(has_orient_menu);
        QVERIFY(has_swap_menu);
        QVERIFY(has_center_menu);

        auto ctx = win.buildVideoContextMenu();
        bool ctx_has_horiz = false;
        bool ctx_has_gain = false;
        for (QAction* a : ctx->actions()) {
            if (a->menu() && a->text() == QStringLiteral("Compare")) {
                for (QAction* sub : a->menu()->actions()) {
                    if (sub->text().contains(QStringLiteral("Horizontal Split Wipe"))) {
                        ctx_has_horiz = true;
                    }
                    if (sub->menu() && sub->text().contains(QStringLiteral("Difference Gain"))) {
                        ctx_has_gain = true;
                    }
                }
            }
        }
        QVERIFY(ctx_has_horiz);
        QVERIFY(ctx_has_gain);

        // Trigger Split Wipe without manually pinning -> auto-pins Tab 0 as Compare B!
        auto* vp = win.previewPane()->viewport();
        QVERIFY(!vp->isCompareStripVisible());
        act_split_wipe->trigger();
        QTest::qWait(100);

        QVERIFY(vp->hasCompareFrame());
        QVERIFY(vp->isCompareStripVisible());
        QCOMPARE(vp->viewportState().compare_mode, render::CompareMode::SplitWipe);
        QVERIFY(vp->compareSideALabel()->text().startsWith(QStringLiteral("Left (A):")));
        QVERIFY(vp->compareSideBLabel()->text().startsWith(QStringLiteral("Right (B):")));
        QCOMPARE(vp->compareSplitPosButton()->text(), QStringLiteral("50%"));
        captureDesktopShot(&win, QStringLiteral("split_wipe_vertical_dark.png"));

        // Hover over circular SDF grip knob -> split_hovered becomes true + SplitHCursor
        QWidget* canvas = vp->canvasWidget();
        QVERIFY(canvas != nullptr);
        const QPointF knob_center(canvas->width() * 0.5, canvas->height() * 0.5);
        {
            QMouseEvent hover(QEvent::MouseMove, knob_center, canvas->mapToGlobal(knob_center),
                              Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &hover);
        }
        QVERIFY(vp->viewportState().split_hovered);
        QCOMPARE(canvas->cursor().shape(), Qt::SplitHCursor);

        // Drag circular SDF knob in 2D to (35%, 28%) -> updates both split_pos & split_handle_pos!
        const QPointF drag_pt(canvas->width() * 0.35, canvas->height() * 0.28);
        {
            QMouseEvent press(QEvent::MouseButtonPress, knob_center,
                              canvas->mapToGlobal(knob_center), Qt::LeftButton, Qt::LeftButton,
                              Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QVERIFY(vp->viewportState().split_dragging);

            QMouseEvent move(QEvent::MouseMove, drag_pt, canvas->mapToGlobal(drag_pt), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);
            QVERIFY(std::abs(vp->viewportState().split_pos - 0.35f) < 0.02f);
            QVERIFY(std::abs(vp->viewportState().split_handle_pos - 0.28f) < 0.03f);
            QCOMPARE(vp->compareSplitPosButton()->text(), QStringLiteral("35%"));
            captureDesktopShot(&win, QStringLiteral("split_wipe_dragging_dark.png"));

            QMouseEvent release(QEvent::MouseButtonRelease, drag_pt, canvas->mapToGlobal(drag_pt),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);
            QVERIFY(!vp->viewportState().split_dragging);
        }

        // Shift+drag snaps split_pos cleanly to exact 5% increment (0.62 -> 0.60)
        {
            const QPointF snap_pt(canvas->width() * 0.62, canvas->height() * 0.50);
            QMouseEvent press(QEvent::MouseButtonPress, drag_pt, canvas->mapToGlobal(drag_pt),
                              Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QMouseEvent move(QEvent::MouseMove, snap_pt, canvas->mapToGlobal(snap_pt), Qt::NoButton,
                             Qt::LeftButton, Qt::ShiftModifier);
            QCoreApplication::sendEvent(canvas, &move);
            QMouseEvent release(QEvent::MouseButtonRelease, snap_pt, canvas->mapToGlobal(snap_pt),
                                Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
            QCoreApplication::sendEvent(canvas, &release);
            QVERIFY(std::abs(vp->viewportState().split_pos - 0.60f) < 0.005f);
            QCOMPARE(vp->compareSplitPosButton()->text(), QStringLiteral("60%"));
        }

        // Double-click on divider resets split_pos & split_handle_pos to 50% without leaving Fit
        {
            const QPointF cur_line(canvas->width() * 0.60, canvas->height() * 0.50);
            QMouseEvent dbl(QEvent::MouseButtonDblClick, cur_line, canvas->mapToGlobal(cur_line),
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &dbl);
            QVERIFY(std::abs(vp->viewportState().split_pos - 0.50f) < 0.005f);
            QVERIFY(std::abs(vp->viewportState().split_handle_pos - 0.50f) < 0.005f);
            QVERIFY(vp->viewportState().fit_to_window);
        }

        // Swap A <-> B via HUD button updates shader flag & side badges
        vp->compareSwapButton()->click();
        QVERIFY(vp->viewportState().split_swap);
        QVERIFY(vp->compareSideALabel()->text().startsWith(QStringLiteral("Left (B):")));
        QVERIFY(vp->compareSideBLabel()->text().startsWith(QStringLiteral("Right (A):")));

        // Toggle Horizontal Split-Wipe via HUD button and drag vertically
        vp->compareOrientationButton()->click();
        QCOMPARE(vp->viewportState().split_orientation, render::SplitOrientation::Horizontal);
        QVERIFY(vp->compareSideALabel()->text().startsWith(QStringLiteral("Top (B):")));
        QVERIFY(vp->compareSideBLabel()->text().startsWith(QStringLiteral("Bottom (A):")));

        {
            const QPointF h_start(canvas->width() * 0.50, canvas->height() * 0.50);
            const QPointF h_drag(canvas->width() * 0.65, canvas->height() * 0.40);
            QMouseEvent press(QEvent::MouseButtonPress, h_start, canvas->mapToGlobal(h_start),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QMouseEvent move(QEvent::MouseMove, h_drag, canvas->mapToGlobal(h_drag), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);
            QMouseEvent release(QEvent::MouseButtonRelease, h_drag, canvas->mapToGlobal(h_drag),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);
            QVERIFY(std::abs(vp->viewportState().split_pos - 0.40f) < 0.02f);
            QCOMPARE(vp->compareSplitPosButton()->text(), QStringLiteral("40%"));
        }
        captureDesktopShot(&win, QStringLiteral("split_wipe_horizontal_dark.png"));

        win.applyTheme(AppTheme::Light);
        QTest::qWait(140);
        captureDesktopShot(&win, QStringLiteral("split_wipe_horizontal_light.png"));
        win.applyTheme(AppTheme::Dark);
        QTest::qWait(100);

        // Diff Heatmap mode exposes cycling Gain button in Compare HUD
        auto st = vp->viewportState();
        st.compare_mode = render::CompareMode::DiffHeatmap;
        win.previewPane()->applyViewportState(st);
        QVERIFY(vp->compareGainButton()->isVisible());
        QCOMPARE(vp->compareGainButton()->text(), QStringLiteral("Gain 8\u00D7"));
        vp->compareGainButton()->click();
        QCOMPARE(vp->compareGainButton()->text(), QStringLiteral("Gain 16\u00D7"));
        captureDesktopShot(&win, QStringLiteral("diff_heatmap_dark.png"));

        // Clear button resets Compare B cleanly and hides the Compare HUD strip
        vp->compareClearButton()->click();
        QVERIFY(!vp->hasCompareFrame());
        QVERIFY(!vp->isCompareStripVisible());
        QCOMPARE(vp->viewportState().compare_mode, render::CompareMode::Single);

        clearTopMost(&win);
        win.close();
    }

    void cropOverlayCornerDragAndZoomedOutHandlesScreenshot() {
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

        {
            QSignalSpy frame_spy(win.tabManager(), &TabManager::tabFrameReady);
            const std::string cur = win.editorPane()->utf8Text();
            win.editorPane()->editor()->replaceByteRange(
                0, cur.size(),
                "ColorBarsHD(width=1160, height=580)\nConvertToYUV420(matrix=\"Rec709\")\n"
                "AddBorders(60, 70, 60, 70, color=$000000)\n");
            win.triggerReload();
            QTRY_VERIFY_WITH_TIMEOUT(frame_spy.count() >= 1 &&
                                         win.tabManager()->activeTab()->clip_info.has_value() &&
                                         win.tabManager()->activeTab()->clip_info->width == 1280,
                                     8000);
        }

        win.openCropEditor();
        QTest::qWait(80);
        auto* dlg = win.cropEditorDialog();
        QVERIFY(dlg != nullptr && dlg->isVisible());
        dlg->setMargins({60, 70, 60, 70}, /*emit_signal=*/true);
        // Move floating dialog to bottom-right so top-left crop handles are completely unobstructed
        dlg->move(win.geometry().right() - dlg->width() - 24,
                  win.geometry().bottom() - dlg->height() - 48);
        QTest::qWait(100);

        auto* vp = win.previewPane()->viewport();
        QWidget* canvas = vp->canvasWidget();
        QVERIFY(canvas != nullptr);

        // Hover near Top-Left crop corner (60, 70) -> selects CropEdge::TopLeft & SizeFDiagCursor
        const QPointF tl_pt = imageToCanvasLogical(vp, 60.0, 70.0, 1280, 720);
        {
            QMouseEvent hover(QEvent::MouseMove, tl_pt, canvas->mapToGlobal(tl_pt), Qt::NoButton,
                              Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &hover);
        }
        QCOMPARE(vp->cropOverlay().highlight_edge, render::CropEdge::TopLeft);
        QCOMPARE(canvas->cursor().shape(), Qt::SizeFDiagCursor);
        captureDesktopShot(&win, QStringLiteral("crop_handles_fit_dark.png"));

        // Drag Top-Left corner inward to (120, 110) -> updates BOTH Left and Top simultaneously!
        const QPointF tl_drag = imageToCanvasLogical(vp, 120.0, 110.0, 1280, 720);
        {
            QMouseEvent press(QEvent::MouseButtonPress, tl_pt, canvas->mapToGlobal(tl_pt),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QVERIFY(vp->cropOverlay().dragging);

            QMouseEvent move(QEvent::MouseMove, tl_drag, canvas->mapToGlobal(tl_drag), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);

            QMouseEvent release(QEvent::MouseButtonRelease, tl_drag, canvas->mapToGlobal(tl_drag),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);
            QVERIFY(!vp->cropOverlay().dragging);
        }
        QVERIFY(std::abs(dlg->margins().left - 120) <= 6);
        QVERIFY(std::abs(dlg->margins().top - 110) <= 6);
        QCOMPARE(dlg->margins().right, 60);
        QCOMPARE(dlg->margins().bottom, 70);

        // Drag Bottom-Right corner (1220, 650) inward to (1140, 590) -> updates Right & Bottom!
        const QPointF br_pt = imageToCanvasLogical(vp, 1220.0, 650.0, 1280, 720);
        const QPointF br_drag = imageToCanvasLogical(vp, 1140.0, 590.0, 1280, 720);
        {
            QMouseEvent press(QEvent::MouseButtonPress, br_pt, canvas->mapToGlobal(br_pt),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QCOMPARE(vp->cropOverlay().highlight_edge, render::CropEdge::BottomRight);

            QMouseEvent move(QEvent::MouseMove, br_drag, canvas->mapToGlobal(br_drag), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);

            QMouseEvent release(QEvent::MouseButtonRelease, br_drag, canvas->mapToGlobal(br_drag),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);
        }
        QVERIFY(std::abs(dlg->margins().right - 140) <= 6);
        QVERIFY(std::abs(dlg->margins().bottom - 130) <= 6);

        clearTopMost(&win);
        win.close();
    }
};

}  // namespace avsprism::ui

QTEST_MAIN(avsprism::ui::CompareOverlayUiTest)
#include "ui_compare_overlay_test.moc"
