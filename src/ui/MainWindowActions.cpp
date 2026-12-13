#include "ui/MainWindow.h"
#include "render/FrameExport.h"
#include "render/GpuScopes.h"
#include "ui/panels/CommandPalette.h"
#include "ui/panels/PluginManagerDialog.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QImage>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QSignalBlocker>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace avsprism::ui {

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
        QStringLiteral("  %1\u00D7%2 \u2022 %3 \u2022 %4 fps \u2022 %5 frames%6")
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
