#include "ui/MainWindow.h"
#include "avs/AvsPixelFormat.h"
#include "engine/ExtensionTemplates.h"
#include "engine/SymbolNavigator.h"
#include "ui/panels/ExtensionTemplatesDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QGuiApplication>
#include <QMetaObject>
#include <QScreen>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <system_error>
#include <vector>

namespace avsprism::ui {

void MainWindow::openResizeCalculator() {
    if (resize_calc_ == nullptr) {
        resize_calc_ = new ResizeCalculatorDialog(settings_.resize_calc, theme_, this);
        connect(resize_calc_, &ResizeCalculatorDialog::configChanged, this,
                [this](const engine::ResizeCalcConfig& updated) {
                    saveSettingsPatch([&updated](engine::AppSettings& s) { s.resize_calc = updated; });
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

namespace {

std::string pathToUtf8Str(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

bool isAvsScriptExtension(const std::filesystem::path& p) {
    const std::string ext = engine::ExtensionTemplateSet::normalizeExtension(
        pathToUtf8Str(p.extension()));
    return ext == "avs" || ext == "avsi";
}

std::string normalizedPathKey(const std::filesystem::path& p) {
    if (p.empty()) {
        return {};
    }
    std::error_code ec;
    auto norm = std::filesystem::weakly_canonical(p, ec);
    if (ec) {
        norm = p.lexically_normal();
    }
    norm.make_preferred();
    std::string key = pathToUtf8Str(norm);
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return key;
}

}  // namespace

void MainWindow::syncEditorAutoloadDirs() {
    std::vector<std::filesystem::path> merged;
    std::vector<std::string> seen;
    auto append = [&](const std::vector<std::filesystem::path>& list) {
        for (const auto& d : list) {
            const std::string key = normalizedPathKey(d);
            if (!key.empty() && std::find(seen.begin(), seen.end(), key) == seen.end()) {
                seen.push_back(key);
                merged.push_back(d);
            }
        }
    };
    if (tabs_ != nullptr) {
        append(tabs_->autoloadDirs());
    }
    append(system_autoload_dirs_);
    editor_->setAutoloadDirs(std::move(merged));
}

int MainWindow::findOpenTabByPath(const std::filesystem::path& path) const {
    if (tabs_ == nullptr || path.empty()) {
        return -1;
    }
    const std::string target = normalizedPathKey(path);
    if (target.empty()) {
        return -1;
    }
    for (int i = 0; i < tabs_->count(); ++i) {
        const auto* t = tabs_->tabAt(i);
        if (t != nullptr && !t->file_path.empty() && normalizedPathKey(t->file_path) == target) {
            return i;
        }
    }
    return -1;
}

void MainWindow::gotoDefinitionAtCursor() {
    if (isEmptyState()) {
        return;
    }
    gotoDefinitionAt(editor_->editor()->cursorByteOffset());
}

void MainWindow::gotoDefinitionAt(std::size_t byte_offset) {
    if (isEmptyState()) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        return;
    }

    const std::string src = editor_->utf8Text();
    const auto nav_ctx = editor_->buildNavigationContext(src);
    const auto def = engine::SymbolNavigator::resolveDefinition(nav_ctx, byte_offset);
    if (!def.has_value()) {
        if (const auto hover = engine::SymbolNavigator::resolveHover(nav_ctx, byte_offset)) {
            (void)editor_->triggerHoverAtOffset(byte_offset);
            flashStatusMessage(QStringLiteral("%1 (%2) has no script source file")
                                   .arg(QString::fromUtf8(hover->title),
                                        QString::fromUtf8(hover->badge)));
        } else {
            flashStatusMessage(QStringLiteral("No definition found at cursor"));
        }
        return;
    }

    const NavLocation origin{
        .tab_id = tab->id,
        .file_path = tab->file_path,
        .line = editor_->editor()->currentLine1Based(),
        .column = editor_->editor()->currentColumn1Based(),
    };
    if (nav_back_stack_.empty() || nav_back_stack_.back().tab_id != origin.tab_id ||
        nav_back_stack_.back().line != origin.line ||
        nav_back_stack_.back().column != origin.column) {
        if (nav_back_stack_.size() >= 64) {
            nav_back_stack_.erase(nav_back_stack_.begin());
        }
        nav_back_stack_.push_back(origin);
    }

    editor_->hidePopups();
    if (def->is_current_file) {
        editor_->gotoLineColumn(def->line, def->column);
        flashStatusMessage(QStringLiteral("Jumped to %1 (line %2)")
                               .arg(QString::fromUtf8(def->symbol_name))
                               .arg(def->line));
        return;
    }

    const int existing_idx = findOpenTabByPath(def->file_path);
    if (existing_idx >= 0) {
        if (tab_bar_->currentIndex() != existing_idx) {
            tab_bar_->setCurrentIndex(existing_idx);
        }
    } else {
        openScriptFile(def->file_path);
    }
    editor_->gotoLineColumn(def->line, def->column);
    flashStatusMessage(QStringLiteral("Jumped to %1 (%2:%3)")
                           .arg(QString::fromUtf8(def->symbol_name),
                                QString::fromUtf8(pathToUtf8Str(def->file_path.filename())))
                           .arg(def->line));
}

void MainWindow::navigateBack() {
    if (nav_back_stack_.empty()) {
        flashStatusMessage(QStringLiteral("Navigation history is empty"));
        return;
    }
    const NavLocation target = std::move(nav_back_stack_.back());
    nav_back_stack_.pop_back();

    int target_idx = -1;
    for (int i = 0; i < tabs_->count(); ++i) {
        if (const auto* t = tabs_->tabAt(i); t != nullptr && t->id == target.tab_id) {
            target_idx = i;
            break;
        }
    }
    if (target_idx < 0 && !target.file_path.empty()) {
        target_idx = findOpenTabByPath(target.file_path);
        if (target_idx < 0) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(target.file_path, ec) && !ec) {
                openScriptFile(target.file_path);
                target_idx = tabs_->activeIndex();
            }
        }
    }
    if (target_idx < 0) {
        flashStatusMessage(QStringLiteral("Previous location is no longer available"));
        return;
    }

    editor_->hidePopups();
    if (tab_bar_->currentIndex() != target_idx) {
        tab_bar_->setCurrentIndex(target_idx);
    }
    editor_->gotoLineColumn(target.line, target.column);
    if (const auto* t = tabs_->activeTab()) {
        flashStatusMessage(QStringLiteral("Navigated back to %1:%2").arg(t->title).arg(target.line));
    }
}

void MainWindow::openExtensionTemplatesDialog() {
    if (options_.enable_session_persistence) {
        if (const auto on_disk = engine::AppSettings::load(settingsFilePath());
            on_disk.has_value()) {
            settings_.extension_templates = on_disk->extension_templates;
        }
    }
    ExtensionTemplatesDialog dlg(settings_.extension_templates, theme_, this);
    if (dlg.exec() == QDialog::Accepted) {
        const auto updated = dlg.templates();
        saveSettingsPatch([&updated](engine::AppSettings& s) {
            s.extension_templates = updated;
        });
        flashStatusMessage(QStringLiteral("Updated extension-based templates"));
    }
}

void MainWindow::insertSourceFileDialog() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this, QStringLiteral("Insert Source File(s)"), QString(),
        QStringLiteral(
            "Media & Index Files (*.mkv *.mp4 *.avi *.m2ts *.ts *.mov *.mpg *.mpeg *.vob *.webm "
            "*.wmv *.flv *.d2v *.dga *.dgi *.png *.jpg *.jpeg *.bmp *.tif *.tiff *.wav *.flac "
            "*.mp3 *.avs *.avsi *.dll);;All Files (*)"));
    if (files.isEmpty()) {
        return;
    }
    if (isEmptyState()) {
        handleDroppedFiles(files, FileDropTarget::Workspace);
    } else {
        handleDroppedFiles(files, FileDropTarget::Editor, editor_->editor()->cursorByteOffset());
    }
}

void MainWindow::openInputFile(const std::filesystem::path& path) {
    if (!path.empty()) {
        openInputFiles({path});
    }
}

void MainWindow::openInputFiles(const std::vector<std::filesystem::path>& paths) {
    std::vector<std::filesystem::path> resolved;
    resolved.reserve(paths.size());
    for (const auto& raw : paths) {
        if (raw.empty()) {
            continue;
        }
        std::error_code ec;
        std::filesystem::path p = std::filesystem::absolute(raw, ec);
        if (ec) {
            p = raw;
        }
        p.make_preferred();
        ec.clear();
        if (std::filesystem::is_regular_file(p, ec) && !ec) {
            resolved.push_back(std::move(p));
        }
    }
    if (resolved.empty()) {
        return;
    }

    for (const auto& p : resolved) {
        if (isAvsScriptExtension(p)) {
            if (const int existing = findOpenTabByPath(p); existing >= 0) {
                selectTab(existing);
            } else {
                openScriptFile(p);
            }
            continue;
        }
        const auto exp = engine::expandTemplateForFile(
            settings_.extension_templates,
            engine::TemplateExpandOptions{
                .file_path = p,
                .script_dir = {},
                .search_filesystem = true,
            });
        std::string script = exp.expanded_text;
        if (!script.empty() && script.back() != '\n') {
            script.push_back('\n');
        }
        const QString title = QString::fromUtf8(pathToUtf8Str(p.filename())) + QStringLiteral(".avs");
        newTab(title, QString::fromUtf8(script));
        if (auto* t = tabs_->activeTab()) {
            t->dirty = true;
            refreshTabTitle(tabs_->activeIndex());
        }
    }

    if (resolved.size() == 1) {
        flashStatusMessage(QStringLiteral("Opened %1")
                               .arg(QString::fromUtf8(pathToUtf8Str(resolved.front().filename()))));
    } else {
        flashStatusMessage(QStringLiteral("Opened %1 files").arg(resolved.size()));
    }
}

void MainWindow::handleDroppedFiles(const QStringList& paths, FileDropTarget target,
                                    std::size_t editor_offset) {
    std::vector<std::filesystem::path> files;
    files.reserve(static_cast<std::size_t>(paths.size()));
    for (const QString& qpath : paths) {
        if (qpath.isEmpty()) {
            continue;
        }
        std::filesystem::path p(qpath.toStdWString());
        p.make_preferred();
        std::error_code ec;
        if (std::filesystem::is_regular_file(p, ec) && !ec) {
            files.push_back(std::move(p));
        }
    }
    if (files.empty()) {
        return;
    }

    if (target == FileDropTarget::Workspace || isEmptyState()) {
        openInputFiles(files);
        return;
    }

    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        return;
    }

    const std::string cur_script = editor_->utf8Text();
    const bool was_empty = editor_->text().trimmed().isEmpty();
    const bool all_avs = std::all_of(files.begin(), files.end(), isAvsScriptExtension);
    if (was_empty && tab->file_path.empty() && all_avs) {
        const int empty_idx = tabs_->activeIndex();
        for (const auto& p : files) {
            openScriptFile(p);
        }
        if (empty_idx >= 0 && empty_idx < tabs_->count()) {
            onTabCloseRequested(empty_idx);
        }
        return;
    }

    const std::filesystem::path script_dir =
        tab->file_path.empty() ? std::filesystem::path{} : tab->file_path.parent_path();
    std::string joined;
    std::string last_matched_ext;
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto exp = engine::expandTemplateForFile(
            settings_.extension_templates,
            engine::TemplateExpandOptions{
                .file_path = files[i],
                .script_dir = script_dir,
                .search_filesystem = true,
            });
        last_matched_ext = exp.matched_extension;
        if (i > 0 && !joined.empty() && joined.back() != '\n') {
            joined.push_back('\n');
        }
        joined.append(exp.expanded_text);
    }

    const std::size_t off = (editor_offset == std::string::npos)
                                ? editor_->editor()->cursorByteOffset()
                                : std::min(editor_offset, cur_script.size());
    const auto ins = engine::insertTemplateIntoScript(cur_script, off, joined);

    if (editor_->editor()->nativeScintillaHwnd() == nullptr) {
        const QString updated = QString::fromUtf8(ins.updated_script);
        editor_->setText(updated);
        tab->script_text = updated;
        tab->script_modified_since_compile = true;
        if (!tab->dirty) {
            tab->dirty = true;
            refreshTabTitle(tabs_->activeIndex());
        }
        slider_panel_->syncFromScript(updated);
    } else if (was_empty) {
        editor_->editor()->replaceByteRange(0, cur_script.size(), ins.updated_script,
                                            ins.new_caret_offset);
    } else {
        const std::size_t delta_len = ins.updated_script.size() - cur_script.size();
        const std::string delta = ins.updated_script.substr(off, delta_len);
        editor_->editor()->replaceByteRange(off, off, delta, delta.size());
    }

    if (was_empty && tab->file_path.empty() && files.size() == 1 &&
        tab->title.startsWith(QStringLiteral("Untitled"))) {
        tab->title =
            QString::fromUtf8(pathToUtf8Str(files.front().filename())) + QStringLiteral(".avs");
        refreshTabTitle(tabs_->activeIndex());
    }

    editor_->focusEditor();
    if (was_empty) {
        reloadActiveTab();
    }

    if (files.size() == 1) {
        const QString fname = QString::fromUtf8(pathToUtf8Str(files.front().filename()));
        const QString ext_tag = (last_matched_ext == "*")
                                    ? QStringLiteral("default")
                                    : QStringLiteral(".%1").arg(QString::fromStdString(last_matched_ext));
        flashStatusMessage(QStringLiteral("Inserted %1 (%2 template)").arg(fname, ext_tag));
    } else {
        flashStatusMessage(QStringLiteral("Inserted templates for %1 files").arg(files.size()));
    }
}

void MainWindow::updateTabImports(ScriptTab& tab) {
    tab.imported_files.clear();
    const QByteArray utf8 = tab.script_text.toUtf8();
    const std::string src(utf8.constData(), static_cast<std::size_t>(utf8.size()));
    const auto analysis = engine::ScriptAnalyzer::analyze(src);
    if (analysis.import_paths.empty()) {
        return;
    }
    engine::NavigationContext nav_ctx = editor_->buildNavigationContext(src);
    nav_ctx.current_file_path = tab.file_path;
    const auto imported = engine::SymbolNavigator::collectTransitiveImports(nav_ctx, analysis);
    tab.imported_files.reserve(imported.size());
    for (const auto& imp : imported) {
        if (!imp.path.empty()) {
            tab.imported_files.push_back(imp.path);
        }
    }
}

void MainWindow::syncWatchedScriptFiles() {
    std::vector<std::filesystem::path> paths;
    if (tabs_ != nullptr) {
        for (int i = 0; i < tabs_->count(); ++i) {
            const auto* t = tabs_->tabAt(i);
            if (t == nullptr) {
                continue;
            }
            if (!t->file_path.empty()) {
                paths.push_back(t->file_path);
            }
            for (const auto& imp : t->imported_files) {
                if (!imp.empty()) {
                    paths.push_back(imp);
                }
            }
        }
    }
    script_watcher_.setWatchedPaths(paths);
}

void MainWindow::applyExternalReloadToTab(int index, const QString& disk_text) {
    auto* tab = tabs_->tabAt(index);
    if (tab == nullptr) {
        return;
    }
    tab->script_text = disk_text;
    tab->dirty = false;
    tab->script_modified_since_compile = false;
    tab->pending_external_script.reset();
    tab->pending_external_conflict = false;
    refreshTabTitle(index);

    if (index == tabs_->activeIndex()) {
        debounce_timer_->stop();
        syncing_editor_ = true;
        editor_->hideExternalChangeBar();
        editor_->setTextPreservingState(disk_text);
        slider_panel_->syncFromScript(disk_text, true);
        syncing_editor_ = false;
    }

    updateTabImports(*tab);
    syncWatchedScriptFiles();
    tabs_->compileTab(index, disk_text);
    flashStatusMessage(QStringLiteral("Reloaded %1 (modified externally)").arg(tab->title), 2500);
}

void MainWindow::onExternalFileChanged(const std::filesystem::path& path,
                                       const QString& disk_text) {
    if (tabs_ == nullptr || isEmptyState()) {
        return;
    }
    const std::string changed_key = engine::ScriptFileWatcher::normalizePathKey(path);
    if (changed_key.empty()) {
        return;
    }

    const int direct_idx = findOpenTabByPath(path);
    if (direct_idx >= 0) {
        if (auto* tab = tabs_->tabAt(direct_idx)) {
            const QString cur_text =
                (direct_idx == tabs_->activeIndex()) ? editor_->text() : tab->script_text;
            if (disk_text == cur_text) {
                tab->dirty = false;
                tab->pending_external_script.reset();
                tab->pending_external_conflict = false;
                refreshTabTitle(direct_idx);
                if (direct_idx == tabs_->activeIndex()) {
                    editor_->hideExternalChangeBar();
                }
            } else if (!tab->dirty && settings_.editor.auto_reload_external_changes) {
                applyExternalReloadToTab(direct_idx, disk_text);
            } else {
                tab->pending_external_script = disk_text;
                tab->pending_external_conflict = tab->dirty;
                if (direct_idx == tabs_->activeIndex()) {
                    editor_->showExternalChangeBar(tab->title, tab->dirty);
                }
                flashStatusMessage(
                    tab->dirty
                        ? QStringLiteral("%1 modified on disk (unsaved edits kept)").arg(tab->title)
                        : QStringLiteral("%1 modified outside AvsPrism").arg(tab->title),
                    3000);
            }
        }
    }

    // Recompile any open tab that transitively imports the externally modified script
    if (!settings_.editor.auto_reload_external_changes) {
        return;
    }
    bool imports_updated = false;
    const QString changed_name = QString::fromUtf8(pathToUtf8Str(path.filename()));
    for (int i = 0; i < tabs_->count(); ++i) {
        if (i == direct_idx) {
            continue;
        }
        auto* tab = tabs_->tabAt(i);
        if (tab == nullptr) {
            continue;
        }
        const bool depends = std::any_of(
            tab->imported_files.begin(), tab->imported_files.end(),
            [&](const std::filesystem::path& imp) {
                return engine::ScriptFileWatcher::normalizePathKey(imp) == changed_key;
            });
        if (!depends) {
            continue;
        }
        const QString src = (i == tabs_->activeIndex()) ? editor_->text() : tab->script_text;
        tab->script_text = src;
        updateTabImports(*tab);
        imports_updated = true;
        tabs_->compileTab(i, src);
        flashStatusMessage(
            QStringLiteral("Refreshed %1 (%2 modified externally)").arg(tab->title, changed_name),
            2500);
    }
    if (imports_updated) {
        syncWatchedScriptFiles();
    }
}

void MainWindow::acceptPendingExternalReload() {
    const int idx = tabs_->activeIndex();
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->pending_external_script.has_value()) {
        editor_->hideExternalChangeBar();
        return;
    }
    const QString disk_text = *tab->pending_external_script;
    applyExternalReloadToTab(idx, disk_text);
}

void MainWindow::dismissPendingExternalReload() {
    if (auto* tab = tabs_->activeTab()) {
        tab->pending_external_script.reset();
        tab->pending_external_conflict = false;
    }
    editor_->hideExternalChangeBar();
}

}  // namespace avsprism::ui
