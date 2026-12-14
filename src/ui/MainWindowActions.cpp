#include "ui/MainWindow.h"
#include "render/FrameExport.h"
#include "render/GpuScopes.h"
#include "ui/Win11Dwm.h"
#include "ui/panels/CommandPalette.h"
#include "ui/panels/PluginManagerDialog.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace avsprism::ui {

void MainWindow::cycleTab(int delta) {
    if (tabs_->count() <= 1) {
        return;
    }
    const int next = (tabs_->activeIndex() + delta + tabs_->count()) % tabs_->count();
    tab_bar_->setCurrentIndex(next);
}

void MainWindow::toggleFocusBetweenPanes() {
    if (preview_->viewport()->hasPreviewFocus()) {
        editor_->focusEditor();
        updateFocusBadge(false);
    } else {
        preview_->focusPreview();
        updateFocusBadge(true);
    }
}

void MainWindow::updateFocusBadge(bool video_focused) {
    const auto c = ThemeManager::colors(theme_);
    status_focus_btn_->setText(video_focused ? QStringLiteral("FOCUS: VIDEO")
                                             : QStringLiteral("FOCUS: EDITOR"));
    status_focus_btn_->setStyleSheet(
        QStringLiteral("QToolButton { background: %1; color: %2; border: 1px solid %3; "
                       "border-radius: 4px; padding: 0 8px; min-height: 0px; "
                       "font-family: '%4', Consolas; font-size: 8pt; font-weight: 600; }"
                       "QToolButton:hover { border-color: %5; }")
            .arg(c.control_bg.name(),
                 video_focused ? c.accent.name() : c.text_secondary.name(),
                 video_focused ? c.accent.name() : c.border.name(),
                 ThemeManager::preferredMonoFontFamily(), c.accent.name()));
}

void MainWindow::handleEditorShortcut(EditorAppShortcut sc) {
    const int fps_step = std::max(1, static_cast<int>(preview_->playback().nominalFps()));
    switch (sc) {
        case EditorAppShortcut::Reload: reloadActiveTab(); break;
        case EditorAppShortcut::ToggleFocus: toggleFocusBetweenPanes(); break;
        case EditorAppShortcut::Save: saveActiveTab(false); break;
        case EditorAppShortcut::SaveAs: saveActiveTab(true); break;
        case EditorAppShortcut::SaveSnapshot: saveFrameSnapshotDialog(); break;
        case EditorAppShortcut::CopyFrame: copyFrameToClipboard(); break;
        case EditorAppShortcut::NewTab:
            newTab(QStringLiteral("Untitled %1.avs").arg(tabs_->count() + 1),
                   QStringLiteral("BlankClip(length=240, width=1280, height=720, pixel_type=\"YV12\")\n"));
            break;
        case EditorAppShortcut::OpenFile: openFileDialog(); break;
        case EditorAppShortcut::CloseTab: onTabCloseRequested(tabs_->activeIndex()); break;
        case EditorAppShortcut::NextTab: cycleTab(1); break;
        case EditorAppShortcut::PrevTab: cycleTab(-1); break;
        case EditorAppShortcut::CommandPalette: openCommandPalette(); break;
        case EditorAppShortcut::PlayPause: preview_->togglePlayback(); break;
        case EditorAppShortcut::ToggleBookmark: crop_trim_->toggleBookmarkAtCurrent(); break;
        case EditorAppShortcut::NextBookmark: crop_trim_->jumpNextBookmark(); break;
        case EditorAppShortcut::PrevBookmark: crop_trim_->jumpPrevBookmark(); break;
        case EditorAppShortcut::StepPrevFrame: preview_->stepFrames(-1); break;
        case EditorAppShortcut::StepNextFrame: preview_->stepFrames(1); break;
        case EditorAppShortcut::StepPrevSec: preview_->stepFrames(-fps_step); break;
        case EditorAppShortcut::StepNextSec: preview_->stepFrames(fps_step); break;
        case EditorAppShortcut::ZoomFit: preview_->viewport()->setFitToWindow(); break;
        case EditorAppShortcut::Zoom100: preview_->viewport()->setZoomPercent(100.0); break;
        case EditorAppShortcut::ToggleDrawer: drawer_->toggleCollapsed(); break;
        case EditorAppShortcut::GotoFrame: gotoFrameDialog(); break;
    }
}

void MainWindow::gotoFrameDialog() {
    const int max_f = std::max(0, preview_->timeline()->totalFrames() - 1);
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Go to Frame"));
    dlg.setMinimumWidth(280);
    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto* lbl = new QLabel(QStringLiteral("Target frame (0 \u2013 %1):").arg(max_f), &dlg);
    auto* spin = new QSpinBox(&dlg);
    spin->setRange(0, max_f);
    spin->setValue(preview_->timeline()->currentFrame());
    spin->selectAll();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    lay->addWidget(lbl);
    lay->addWidget(spin);
    lay->addWidget(buttons);
    dlg.ensurePolished();
    applyWin11WindowChrome(&dlg, theme_ == AppTheme::Dark);
    spin->setFocus();
    if (dlg.exec() == QDialog::Accepted) {
        preview_->jumpToFrame(spin->value());
    }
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
    const QString base_name = QString::fromStdWString(out_path.filename().wstring());
    beginActivity("snapshot", QStringLiteral("Saving %1...").arg(base_name));
    bg_pool_.submit(engine::TaskPriority::Normal,
                    [this, img = std::move(*rendered), out_path, base_name](std::stop_token) {
                        auto res = render::exportRgba8ToFile(img.rgba8, img.width, img.height,
                                                             out_path);
                        QMetaObject::invokeMethod(
                            this,
                            [this, res = std::move(res), base_name]() {
                                endActivity("snapshot");
                                if (!res.has_value()) {
                                    QMessageBox::warning(this, QStringLiteral("Snapshot Failed"),
                                                         QString::fromUtf8(res.error()));
                                } else {
                                    flashStatusMessage(QStringLiteral("Saved %1").arg(base_name));
                                }
                            },
                            Qt::QueuedConnection);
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
        flashStatusMessage(QStringLiteral("Copied frame %1 to clipboard").arg(tab->current_frame));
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
        flashStatusMessage(QStringLiteral("Autocrop: %1")
                               .arg(QString::fromStdString(crop->formatAvsCrop())));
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
    theme_ = loaded->dark_theme ? AppTheme::Dark : AppTheme::Light;
    for (const auto& st : loaded->tabs) {
        const int idx = tabs_->createTab(QString::fromUtf8(st.title),
                                         QString::fromUtf8(st.script_text), st.file_path);
        if (auto* tab = tabs_->tabAt(idx)) {
            tab->current_frame = st.current_frame;
            tab->dirty = st.dirty;
        }
        {
            const QSignalBlocker b(tab_bar_);
            tab_bar_->addTab(QString::fromUtf8(st.title));
            attachTabCloseButton(idx);
            refreshTabTitle(idx);
        }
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
        status_avs_->setText(QStringLiteral("AviSynth+ Not Loaded"));
        return;
    }
    const auto& c = avs_lib_->capabilities();
    if (plugins > 0 || internals > 0) {
        status_avs_->setText(QStringLiteral("AviSynth+ v%1.%2 (%3 plugins, %4 internal)")
                                 .arg(c.interface_version)
                                 .arg(c.interface_bugfix)
                                 .arg(plugins)
                                 .arg(internals));
    } else {
        status_avs_->setText(QStringLiteral("AviSynth+ v%1.%2 (scanning plugins...)")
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
        preview_->viewport()->isHdrOutputActive() ? QStringLiteral(" \u2022 HDR10") : QString();
    status_clip_->setText(
        QStringLiteral("  \u2022  %1\u00D7%2 \u2022 %3 \u2022 %4 fps \u2022 %5 frames%6")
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

void MainWindow::beginActivity(const std::string& key, const QString& label, int delay_ms,
                               int progress_pct) {
    ActiveTask task;
    task.label = label;
    task.started.start();
    task.delay_ms = delay_ms;
    task.progress_pct = progress_pct;
    task.order = next_task_order_++;
    active_tasks_[key] = task;
    if (!activity_timer_->isActive()) {
        activity_timer_->start();
    }
    refreshActivityBar();
}

void MainWindow::endActivity(const std::string& key) {
    if (active_tasks_.erase(key) == 0) {
        return;
    }
    if (active_tasks_.empty()) {
        activity_timer_->stop();
    }
    refreshActivityBar();
}

void MainWindow::flashStatusMessage(const QString& message, int duration_ms) {
    flash_message_ = message;
    flash_timer_->start(duration_ms);
    refreshActivityBar();
}

void MainWindow::refreshActivityBar() {
    const ActiveTask* visible_task = nullptr;
    for (const auto& [k, t] : active_tasks_) {
        if (t.started.elapsed() < t.delay_ms) {
            continue;
        }
        if (visible_task == nullptr || t.order > visible_task->order) {
            visible_task = &t;
        }
    }

    const auto c = ThemeManager::colors(theme_);
    if (visible_task != nullptr) {
        const qint64 elapsed_ms = visible_task->started.elapsed();
        QString text = visible_task->label;
        if (elapsed_ms >= 500) {
            text += QStringLiteral(" (%1s)").arg(static_cast<double>(elapsed_ms) / 1000.0, 0, 'f', 1);
        }
        status_activity_->setText(text);
        status_activity_->setStyleSheet(
            QStringLiteral("color: %1; font-weight: 500;").arg(c.accent.name()));
        if (visible_task->progress_pct >= 0) {
            status_progress_->setRange(0, 100);
            status_progress_->setValue(std::clamp(visible_task->progress_pct, 0, 100));
        } else if (status_progress_->maximum() != 0) {
            // Indeterminate animated pulsing bar while FFMS2/BestSource indexing or heavy filter runs
            status_progress_->setRange(0, 0);
        }
        return;
    }

    if (status_progress_->maximum() == 0) {
        status_progress_->setRange(0, 100);
    }
    status_progress_->setValue(0);
    if (!flash_message_.isEmpty()) {
        status_activity_->setText(flash_message_);
        status_activity_->setStyleSheet(QStringLiteral("color: %1;").arg(c.text_primary.name()));
    } else {
        status_activity_->setText(QStringLiteral("Ready"));
        status_activity_->setStyleSheet(QStringLiteral("color: %1;").arg(c.text_muted.name()));
    }
}

}  // namespace avsprism::ui
