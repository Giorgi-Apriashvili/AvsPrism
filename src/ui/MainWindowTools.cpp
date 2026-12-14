#include "ui/MainWindow.h"
#include "avs/AvsPixelFormat.h"

#include <QApplication>
#include <QClipboard>
#include <QGuiApplication>
#include <QMetaObject>
#include <QScreen>

#include <algorithm>
#include <cmath>
#include <vector>

namespace avsprism::ui {

void MainWindow::openResizeCalculator() {
    if (resize_calc_ == nullptr) {
        resize_calc_ = new ResizeCalculatorDialog(settings_.resize_calc, theme_, this);
        connect(resize_calc_, &ResizeCalculatorDialog::configChanged, this,
                [this](const engine::ResizeCalcConfig& updated) {
                    settings_.resize_calc = updated;
                    if (options_.enable_session_persistence) {
                        (void)engine::AppSettings::save(engine::AppSettings::defaultSettingsPath(),
                                                        settings_);
                    }
                });
        connect(resize_calc_, &ResizeCalculatorDialog::applyRequested, this,
                &MainWindow::applyResizeFromCalculator);
    } else {
        resize_calc_->setConfig(settings_.resize_calc);
    }

    syncResizeCalculatorContext();
    if (!resize_calc_->isVisible()) {
        resize_calc_->adjustSize();
        const QPoint center = geometry().center();
        const QSize sz = resize_calc_->sizeHint();
        int x = center.x() - sz.width() / 2;
        int y = center.y() - sz.height() / 2;
        if (QScreen* scr = QGuiApplication::screenAt(center)) {
            const QRect avail = scr->availableGeometry();
            x = std::clamp(x, avail.left() + 8,
                           std::max(avail.left() + 8, avail.right() - sz.width() - 8));
            y = std::clamp(y, avail.top() + 8,
                           std::max(avail.top() + 8, avail.bottom() - sz.height() - 8));
        }
        resize_calc_->move(x, y);
    }
    resize_calc_->show();
    resize_calc_->raise();
    resize_calc_->activateWindow();
}

void MainWindow::syncResizeCalculatorContext() {
    if (resize_calc_ == nullptr) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->clip_info.has_value()) {
        return;
    }
    engine::RationalPar par{1, 1};
    if (tab->last_frame) {
        const auto sar_n = tab->last_frame->properties.getInt("_SARNum");
        const auto sar_d = tab->last_frame->properties.getInt("_SARDen");
        if (sar_n.has_value() && sar_d.has_value() && *sar_n > 0 && *sar_d > 0) {
            par = engine::RationalPar{static_cast<int>(*sar_n), static_cast<int>(*sar_d)}.reduced();
        }
    }
    resize_calc_->setInputResolution(tab->clip_info->width, tab->clip_info->height, par);
}

void MainWindow::applyResizeFromCalculator(const QString& resize_command,
                                           engine::CropInsertMode mode) {
    if (mode == engine::CropInsertMode::CopyToClipboard) {
        if (auto* cb = QApplication::clipboard()) {
            cb->setText(resize_command);
        }
        flashStatusMessage(QStringLiteral("Copied %1 to clipboard").arg(resize_command));
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        return;
    }
    const std::string cur_script = editor_->utf8Text();
    const std::size_t cursor_off = editor_->editor()->cursorByteOffset();
    const auto edit = engine::applyResizeCommandToScript(cur_script, cursor_off,
                                                         resize_command.toStdString(), mode);
    const QString updated = QString::fromUtf8(edit.updated_script);
    syncing_editor_ = true;
    editor_->setTextPreservingState(updated);
    syncing_editor_ = false;
    tab->script_text = updated;
    tab->script_modified_since_compile = false;
    if (!tab->dirty) {
        tab->dirty = true;
        refreshTabTitle(tabs_->activeIndex());
    }
    slider_panel_->syncFromScript(updated);
    reloadActiveTab();
    flashStatusMessage(edit.replaced_existing
                           ? QStringLiteral("Updated existing %1").arg(resize_command)
                           : QStringLiteral("Applied %1").arg(resize_command));
}

void MainWindow::openAudioTrimHelper() {
    if (isEmptyState()) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->clip_info.has_value()) {
        flashStatusMessage(QStringLiteral("No active clip for Audio Trim Helper"));
        return;
    }

    if (audio_trim_ == nullptr) {
        audio_trim_ = new AudioTrimDialog(theme_, this);
        connect(audio_trim_, &AudioTrimDialog::loopToggleRequested, this,
                [this](bool play) {
                    if (play) {
                        startAudioTrimLoop();
                    } else {
                        stopAudioTrimLoop();
                    }
                });
        connect(audio_trim_, &AudioTrimDialog::loopWindowChanged, this,
                [this](const engine::AudioLoopWindow& win, int pause_ms) {
                    if (audio_loop_active_) {
                        auto* active = tabs_->activeTab();
                        const int rate =
                            (active && active->clip_info && active->clip_info->audio_sample_rate > 0)
                                ? active->clip_info->audio_sample_rate
                                : 48000;
                        const std::int64_t gap_s =
                            (static_cast<std::int64_t>(pause_ms) * rate) / 1000;
                        audio_engine_.setLoopWindow(win.start_sample, win.end_sample, gap_s);
                    }
                    refreshAudioTrimWaveformAsync(win);
                });
        connect(audio_trim_, &AudioTrimDialog::seekFrameRequested, preview_,
                &PreviewPane::jumpToFrame);
        connect(audio_trim_, &AudioTrimDialog::addTrimRangeRequested, this,
                [this](int start_frame, int end_frame) {
                    crop_trim_->addTrimRangeAndRefresh(start_frame, end_frame);
                    flashStatusMessage(
                        QStringLiteral("Added Trim(%1, %2) to Trim List").arg(start_frame).arg(end_frame));
                });
        connect(audio_trim_, &AudioTrimDialog::applyTrimRequested, this,
                &MainWindow::applyTrimFromAudioHelper);
        connect(audio_trim_, &AudioTrimDialog::dialogClosed, this,
                &MainWindow::stopAudioTrimLoop);
    }

    const bool was_visible = audio_trim_->isVisible();
    syncAudioTrimContext();
    if (!was_visible) {
        audio_trim_->adjustSize();
        const QPoint vp_tl = preview_->viewport()->mapToGlobal(QPoint(0, 0));
        const QSize vp_sz = preview_->viewport()->size();
        const QSize dlg_sz = audio_trim_->sizeHint();
        int x = vp_tl.x() + (vp_sz.width() - dlg_sz.width()) / 2;
        int y = vp_tl.y() + std::max(12, (vp_sz.height() - dlg_sz.height()) / 2);
        if (QScreen* scr = QGuiApplication::screenAt(vp_tl)) {
            const QRect avail = scr->availableGeometry();
            x = std::clamp(x, avail.left() + 8,
                           std::max(avail.left() + 8, avail.right() - dlg_sz.width() - 8));
            y = std::clamp(y, avail.top() + 8,
                           std::max(avail.top() + 8, avail.bottom() - dlg_sz.height() - 8));
        }
        audio_trim_->move(x, y);
    }
    audio_trim_->show();
    audio_trim_->raise();
    audio_trim_->activateWindow();
}

void MainWindow::closeAudioTrimHelper() {
    stopAudioTrimLoop();
    if (audio_trim_ != nullptr && audio_trim_->isVisible()) {
        audio_trim_->hide();
    }
}

void MainWindow::syncAudioTrimContext() {
    if (audio_trim_ == nullptr) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->clip_info.has_value()) {
        closeAudioTrimHelper();
        return;
    }
    audio_trim_->setClipContext(tab->clip_info, tab->current_frame);
}

void MainWindow::startAudioTrimLoop() {
    if (audio_trim_ == nullptr) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->scheduler || !tab->clip_info.has_value() ||
        !tab->clip_info->has_audio || tab->clip_info->audio_sample_rate <= 0) {
        audio_trim_->setLoopPlaying(false);
        audio_trim_->setAudioStatusNote(QStringLiteral("No audio stream in active script"), true);
        return;
    }

    if (preview_->playback().state() == engine::PlaybackState::Playing) {
        preview_->stopPlayback();
    }

    const auto& ci = *tab->clip_info;
    const auto win = audio_trim_->currentLoopWindow();
    if (!win.isValid()) {
        audio_trim_->setLoopPlaying(false);
        return;
    }

    const std::int64_t gap_samples =
        (static_cast<std::int64_t>(audio_trim_->loopPauseMs()) * ci.audio_sample_rate) / 1000;
    audio_engine_.setLoopWindow(win.start_sample, win.end_sample, gap_samples);

    engine::AudioStreamSpec spec{
        .sample_rate = ci.audio_sample_rate,
        .channels = ci.audio_channels,
        .avs_sample_type = ci.audio_sample_type,
        .total_samples = ci.num_audio_samples,
    };
    auto sched = tab->scheduler;
    auto started = audio_engine_.start(
        spec, win.start_sample,
        [sched = std::move(sched)](void* dst, std::int64_t start, std::int64_t count) -> bool {
            return sched->readAudio(dst, start, count).has_value();
        });
    if (!started.has_value()) {
        audio_engine_.clearLoopWindow();
        audio_loop_active_ = false;
        audio_trim_->setLoopPlaying(false);
        audio_trim_->setAudioStatusNote(
            QStringLiteral("Audio device unavailable: %1").arg(QString::fromUtf8(started.error())),
            true);
        return;
    }

    audio_loop_active_ = true;
    audio_trim_->setLoopPlaying(true);
    if (audio_playhead_timer_ != nullptr && !audio_playhead_timer_->isActive()) {
        audio_playhead_timer_->start();
    }
}

void MainWindow::stopAudioTrimLoop() {
    if (audio_playhead_timer_ != nullptr) {
        audio_playhead_timer_->stop();
    }
    if (audio_loop_active_) {
        audio_loop_active_ = false;
        audio_engine_.clearLoopWindow();
        audio_engine_.stop();
    }
    if (audio_trim_ != nullptr) {
        audio_trim_->setLoopPlaying(false);
    }
}

void MainWindow::refreshAudioTrimWaveformAsync(const engine::AudioLoopWindow& window) {
    if (audio_trim_ == nullptr) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->scheduler || !tab->clip_info.has_value() ||
        !tab->clip_info->has_audio || !window.isValid()) {
        audio_trim_->setWaveformData(window, {});
        return;
    }

    const std::uint64_t gen = ++audio_waveform_gen_;
    auto sched = tab->scheduler;
    const auto ci = *tab->clip_info;
    const int bps = std::max(1, avs::audioSampleByteSize(ci.audio_sample_type));

    bg_pool_.submit(
        engine::TaskPriority::Normal,
        [this, sched = std::move(sched), ci, window, bps, gen](std::stop_token stop) {
            if (stop.stop_requested()) {
                return;
            }
            const std::int64_t samples = std::min<std::int64_t>(window.sampleCount(), 960000);
            if (samples <= 0) {
                return;
            }
            std::vector<std::uint8_t> raw(
                static_cast<std::size_t>(samples) * ci.audio_channels * bps);
            if (!sched->readAudio(raw.data(), window.start_sample, samples).has_value() ||
                stop.stop_requested()) {
                return;
            }
            auto peaks = engine::computeWaveformEnvelope(
                raw.data(), static_cast<int>(samples), ci.audio_channels, ci.audio_sample_type, 160);
            QMetaObject::invokeMethod(
                this,
                [this, gen, window, peaks = std::move(peaks)]() mutable {
                    if (gen != audio_waveform_gen_ || audio_trim_ == nullptr) {
                        return;
                    }
                    audio_trim_->setWaveformData(window, std::move(peaks));
                },
                Qt::QueuedConnection);
        });
}

void MainWindow::applyTrimFromAudioHelper(const QString& trim_command,
                                          engine::CropInsertMode mode) {
    if (mode == engine::CropInsertMode::CopyToClipboard) {
        if (auto* cb = QApplication::clipboard()) {
            cb->setText(trim_command);
        }
        flashStatusMessage(QStringLiteral("Copied %1 to clipboard").arg(trim_command));
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        return;
    }
    const std::string cur_script = editor_->utf8Text();
    const std::size_t cursor_off = editor_->editor()->cursorByteOffset();
    const auto edit = engine::applyTrimCommandToScript(cur_script, cursor_off,
                                                       trim_command.toStdString(), mode);
    const QString updated = QString::fromUtf8(edit.updated_script);
    syncing_editor_ = true;
    editor_->setTextPreservingState(updated);
    syncing_editor_ = false;
    tab->script_text = updated;
    tab->script_modified_since_compile = false;
    if (!tab->dirty) {
        tab->dirty = true;
        refreshTabTitle(tabs_->activeIndex());
    }
    slider_panel_->syncFromScript(updated);
    stopAudioTrimLoop();
    reloadActiveTab();
    flashStatusMessage(QStringLiteral("Applied %1").arg(trim_command));
}

}  // namespace avsprism::ui
