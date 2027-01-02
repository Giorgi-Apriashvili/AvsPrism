#include "ui/MainWindow.h"
#include "engine/Updater.h"
#include "render/FrameExport.h"
#include "render/GpuScopes.h"
#include "ui/KeybindingQt.h"
#include "ui/Win11Dwm.h"
#include "ui/panels/CommandPalette.h"
#include "ui/panels/PluginManagerDialog.h"
#include "version.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>

namespace avsprism::ui {

void MainWindow::cycleTab(int delta) {
    if (tabs_->count() <= 1) {
        return;
    }
    const int next = (tabs_->activeIndex() + delta + tabs_->count()) % tabs_->count();
    selectTab(next);
}

void MainWindow::selectTab(int index) {
    if (tabs_ == nullptr || index < 0 || index >= tabs_->count()) {
        return;
    }
    const bool preview_focused = preview_ != nullptr && preview_->viewport()->hasPreviewFocus();
    const bool timeline_focused = preview_ != nullptr && preview_->timeline()->hasFocus();
    const bool editor_focused = editor_ != nullptr && editor_->editor()->hasEditorFocus();

    if (tab_bar_->currentIndex() != index) {
        tab_bar_->setCurrentIndex(index);
    }

    if (preview_focused && !preview_->viewport()->hasPreviewFocus()) {
        preview_->focusPreview();
    } else if (timeline_focused && !preview_->timeline()->hasFocus()) {
        preview_->timeline()->setFocus(Qt::ShortcutFocusReason);
    } else if (editor_focused && !editor_->editor()->hasEditorFocus()) {
        editor_->focusEditor();
    }
}

void MainWindow::refreshTabTooltips() {
    if (tab_bar_ == nullptr || tabs_ == nullptr) {
        return;
    }
    for (int i = 0; i < tab_bar_->count(); ++i) {
        const auto* t = tabs_->tabAt(i);
        QString base = (t != nullptr && !t->file_path.empty())
                           ? QString::fromStdWString(t->file_path.wstring())
                           : (t != nullptr ? t->title : tab_bar_->tabText(i));
        if (i < 9) {
            const auto file_id = static_cast<engine::ActionId>(
                static_cast<std::uint16_t>(engine::ActionId::FileTab1) +
                static_cast<std::uint16_t>(i));
            const auto prev_id = static_cast<engine::ActionId>(
                static_cast<std::uint16_t>(engine::ActionId::PreviewTab1) +
                static_cast<std::uint16_t>(i));
            const QString global_sc = formatShortcutHint(settings_.keybindings, file_id);
            const QString prev_sc = formatShortcutHint(settings_.keybindings, prev_id);
            QStringList hints;
            if (!prev_sc.isEmpty()) {
                hints.push_back(QStringLiteral("%1 in Preview").arg(prev_sc));
            }
            if (!global_sc.isEmpty()) {
                hints.push_back(global_sc);
            }
            if (!hints.isEmpty()) {
                base += QStringLiteral("  \u2014  Tab %1 (%2)")
                            .arg(i + 1)
                            .arg(hints.join(QStringLiteral(" / ")));
            }
        }
        tab_bar_->setTabToolTip(i, base);
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == this && event->type() == QEvent::WindowActivate) {
        script_watcher_.requestRescan();
    }
    // Intercept global tabbing/window shortcuts across every child widget (Video, Timeline,
    // QTabWidget panels, ToolDrawer, Find bar) before Qt focus traversal steals them.
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
        auto* w = qobject_cast<QWidget*>(watched);
        if (w != nullptr && (w == this || isAncestorOf(w)) && w->window() == this) {
            const auto* ke = static_cast<QKeyEvent*>(event);
            const auto chord = qtKeyToChord(ke->key(), ke->modifiers());
            if (const auto act = settings_.keybindings.matchExactScope(
                    chord, engine::ShortcutScope::Global);
                act.has_value()) {
                const bool force_global =
                    (*act == engine::ActionId::FileNextTab ||
                     *act == engine::ActionId::FilePrevTab ||
                     *act == engine::ActionId::FileCloseTab ||
                     *act == engine::ActionId::FileNewTab ||
                     *act == engine::ActionId::EditSettings ||
                     *act == engine::ActionId::EditKeybindings ||
                     engine::isGlobalTabSwitchAction(*act));
                if (force_global) {
                    if (event->type() == QEvent::ShortcutOverride) {
                        event->accept();
                        return true;
                    }
                    dispatchAction(*act);
                    return true;
                }
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::registerAction(engine::ActionId id, QAction* action) {
    if (action != nullptr) {
        action_registry_[id] = action;
    }
}

QAction* MainWindow::registeredAction(engine::ActionId id) const noexcept {
    const auto it = action_registry_.find(id);
    return (it != action_registry_.end()) ? it->second : nullptr;
}

void MainWindow::dispatchAction(engine::ActionId id) {
    if (const auto it = action_registry_.find(id);
        it != action_registry_.end() && it->second != nullptr && it->second->isEnabled()) {
        it->second->trigger();
    }
}

void MainWindow::applyKeybindingsToUi() {
    for (const auto& [id, act] : action_registry_) {
        if (act != nullptr) {
            act->setShortcuts(effectiveQtSequences(settings_.keybindings, id));
        }
    }
    editor_->setKeybindings(&settings_.keybindings);
    preview_->setKeybindings(&settings_.keybindings);

    auto tipWith = [this](const QString& label, engine::ActionId id) {
        const QString sc = formatShortcutHint(settings_.keybindings, id);
        return sc.isEmpty() ? label : QStringLiteral("%1 (%2)").arg(label, sc);
    };
    if (btn_new_tab_ != nullptr) {
        btn_new_tab_->setToolTip(
            tipWith(QStringLiteral("New Script Tab"), engine::ActionId::FileNewTab));
    }
    if (btn_reload_ != nullptr) {
        btn_reload_->setToolTip(
            tipWith(QStringLiteral("Compile & Reload Preview"), engine::ActionId::FileReload));
    }
    if (btn_palette_ != nullptr) {
        btn_palette_->setToolTip(
            tipWith(QStringLiteral("Command Palette"), engine::ActionId::ToolsCommandPalette));
    }
    if (btn_settings_ != nullptr) {
        btn_settings_->setToolTip(
            tipWith(QStringLiteral("Settings"), engine::ActionId::EditSettings));
    }
    refreshTabTooltips();
}

void MainWindow::toggleFocusBetweenPanes() {
    if (isEmptyState()) {
        return;
    }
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
        case EditorAppShortcut::OpenSettings: openSettingsDialog(SettingsPage::Video); break;
        case EditorAppShortcut::CropEditor: openCropEditor(); break;
        case EditorAppShortcut::ResizeCalculator: openResizeCalculator(); break;
        case EditorAppShortcut::AudioTrimHelper: openAudioTrimHelper(); break;
        case EditorAppShortcut::InsertSource: insertSourceFileDialog(); break;
        case EditorAppShortcut::GotoDefinition: gotoDefinitionAtCursor(); break;
        case EditorAppShortcut::NavigateBack: navigateBack(); break;
    }
}

void MainWindow::applySettings(const engine::AppSettings& s, bool persist) {
    const bool autoload_changed = (s.paths.autoload_dirs != settings_.paths.autoload_dirs);
    const bool filter_db_changed = (s.paths.filter_db_path != settings_.paths.filter_db_path);
    settings_ = s;

    preview_->setUpdateWhileDragging(settings_.video.update_while_dragging);
    preview_->setWheelFunction(settings_.video.mouse_wheel);
    auto st = preview_->viewport()->viewportState();
    st.colorimetry.matrix = static_cast<render::ColorMatrix>(
        std::clamp(settings_.video.default_yuv_matrix, 0, 7));
    st.colorimetry.range =
        static_cast<render::ColorRange>(std::clamp(settings_.video.default_color_range, 0, 2));
    st.colorimetry.hdr_output_mode =
        static_cast<render::HdrOutputMode>(std::clamp(settings_.video.default_hdr_output, 0, 2));
    st.colorimetry.tone_map =
        static_cast<render::ToneMapMode>(std::clamp(settings_.video.default_tone_map, 0, 3));
    st.show_pixel_grid = settings_.video.show_pixel_grid;
    st.colorimetry.show_alpha_checkerboard = settings_.video.show_alpha_checkerboard;
    preview_->applyViewportState(st);

    auto_reload_ = settings_.video.auto_refresh_on_edit;
    if (btn_auto_reload_ != nullptr) {
        const QSignalBlocker b(btn_auto_reload_);
        btn_auto_reload_->setChecked(auto_reload_);
    }
    debounce_timer_->setInterval(std::clamp(settings_.video.auto_refresh_debounce_ms, 50, 3000));
    autosave_timer_->setInterval(std::clamp(settings_.paths.autosave_interval_sec, 5, 600) * 1000);

    tabs_->applyCacheSettings(settings_.video.frame_cache_mb, settings_.video.prefetch_ahead,
                              settings_.video.prefetch_behind);
    tabs_->setDefaultIsolationMode(settings_.paths.plugin_isolation);
    tabs_->setAutoRespawnWorker(settings_.paths.auto_respawn_worker);
    tabs_->setAvsDllPath(settings_.paths.avisynth_dll_path);
    if (autoload_changed || !settings_.paths.autoload_dirs.empty()) {
        tabs_->setAutoloadDirs(settings_.paths.autoload_dirs);
        syncEditorAutoloadDirs();
    }
    if (filter_db_changed && !settings_.paths.filter_db_path.empty()) {
        std::error_code ec;
        if (std::filesystem::exists(settings_.paths.filter_db_path, ec)) {
            (void)function_docs_.importAvsPmodFile(settings_.paths.filter_db_path);
        }
    }

    editor_->applySettings(settings_.editor, settings_.autocomplete);
    slider_panel_->applySettings(settings_.sliders);
    applyKeybindingsToUi();
    if (settings_.editor.auto_reload_external_changes && tabs_ != nullptr) {
        for (int i = 0; i < tabs_->count(); ++i) {
            if (auto* t = tabs_->tabAt(i);
                t != nullptr && !t->dirty && t->pending_external_script.has_value()) {
                const QString disk_text = *t->pending_external_script;
                applyExternalReloadToTab(i, disk_text);
            }
        }
    }

    const Qt::Orientation target_orient =
        settings_.editor.vertical_split ? Qt::Vertical : Qt::Horizontal;
    if (splitter_->orientation() != target_orient) {
        splitter_->setOrientation(target_orient);
        splitter_->setSizes(target_orient == Qt::Horizontal ? QList<int>{520, 760}
                                                            : QList<int>{310, 560});
        refreshChromeIcons();
    }

    const AppTheme target_theme = settings_.editor.dark_theme ? AppTheme::Dark : AppTheme::Light;
    if (target_theme != theme_) {
        applyTheme(target_theme);
    }
    if (autoload_changed && avs_lib_) {
        rescanPluginCatalogAsync();
    }
    if (persist && options_.enable_session_persistence) {
        (void)engine::AppSettings::save(settingsFilePath(), settings_);
    }
}

std::filesystem::path MainWindow::settingsFilePath() const {
    return options_.settings_path_override.empty() ? engine::AppSettings::defaultSettingsPath()
                                                   : options_.settings_path_override;
}

std::filesystem::path MainWindow::sessionFilePath() const {
    return options_.session_path_override.empty() ? engine::SessionStore::defaultSessionPath()
                                                  : options_.session_path_override;
}

void MainWindow::saveSettingsPatch(const std::function<void(engine::AppSettings&)>& patch_fn) {
    patch_fn(settings_);
    if (!options_.enable_session_persistence) {
        return;
    }
    const auto path = settingsFilePath();
    engine::AppSettings merged = engine::AppSettings::load(path).value_or(settings_);
    patch_fn(merged);
    (void)engine::AppSettings::save(path, merged);
}

void MainWindow::reloadSettingsFromDiskPreservingRuntime() {
    if (!options_.enable_session_persistence) {
        return;
    }
    if (auto on_disk = engine::AppSettings::load(settingsFilePath()); on_disk.has_value()) {
        settings_ = std::move(*on_disk);
        settings_.editor.dark_theme = (theme_ == AppTheme::Dark);
        settings_.editor.vertical_split = (splitter_->orientation() == Qt::Vertical);
        settings_.video.auto_refresh_on_edit = auto_reload_;
    }
}

void MainWindow::flushRuntimeStateBeforeExit() {
    if (!options_.enable_session_persistence) {
        return;
    }
    std::error_code ec;
    const auto path = settingsFilePath();
    const bool exists = std::filesystem::exists(path, ec) && !ec;
    if (!isEmptyState()) {
        const double zoom = std::clamp(
            static_cast<double>(preview_->viewport()->effectiveZoom()) * 100.0, 10.0, 3200.0);
        saveSettingsPatch([zoom](engine::AppSettings& s) { s.video.last_zoom_percent = zoom; });
    } else if (!exists) {
        (void)engine::AppSettings::save(path, settings_);
    }
    saveSessionSnapshot();
}

void MainWindow::openSettingsDialog(SettingsPage page, bool auto_check_updates) {
    reloadSettingsFromDiskPreservingRuntime();
    SettingsDialog dlg(settings_, theme_, page, this);
    connect(&dlg, &SettingsDialog::settingsApplied, this,
            [this, &dlg](const engine::AppSettings& updated) {
                applySettings(updated, /*persist=*/true);
                dlg.applyTheme(theme_);
            });
    connect(&dlg, &SettingsDialog::extensionTemplatesSaved, this,
            [this](const engine::ExtensionTemplateSet& tmpl) {
                saveSettingsPatch([&tmpl](engine::AppSettings& s) {
                    s.extension_templates = tmpl;
                });
            });
    bool flushed_for_update = false;
    connect(&dlg, &SettingsDialog::aboutToLaunchUpdate, this,
            [this, &flushed_for_update](const engine::AppSettings& updated) {
                applySettings(updated, /*persist=*/true);
                flushRuntimeStateBeforeExit();
                flushed_for_update = true;
            });
    connect(&dlg, &SettingsDialog::restartForUpdateRequested, this,
            [this, &flushed_for_update]() {
                if (!flushed_for_update) {
                    flushRuntimeStateBeforeExit();
                }
                closing_for_update_ = true;
                if (options_.quit_app_on_update_restart) {
                    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
                }
            });
    if (auto_check_updates) {
        QTimer::singleShot(80, &dlg, &SettingsDialog::startUpdateCheck);
    }
    dlg.exec();
}

void MainWindow::checkUpdatesOnStartupAsync() {
    bg_pool_.submit(engine::TaskPriority::Low, [this](std::stop_token stop) {
        auto res = engine::Updater::fetchLatestRelease({}, stop);
        if (!res.has_value() || stop.stop_requested()) {
            return;
        }
        const auto cur = engine::Updater::parseVersion(kVersionString).value_or(engine::SemVer{});
        if (res->version <= cur) {
            return;
        }
        const QString tag = QString::fromStdString(res->tag);
        QMetaObject::invokeMethod(
            this,
            [this, tag]() {
                const auto c = ThemeManager::colors(theme_);
                status_update_btn_->setText(QStringLiteral("Update %1").arg(tag));
                status_update_btn_->setStyleSheet(
                    QStringLiteral("QToolButton { background: %1; color: %2; border: none; "
                                   "border-radius: 4px; padding: 0 8px; min-height: 0px; "
                                   "font-size: 8pt; font-weight: 600; }")
                        .arg(c.accent.name(), c.accent_fg.name()));
                status_update_btn_->show();
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::gotoFrameDialog() {
    if (isEmptyState()) {
        return;
    }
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
                if (isEmptyState()) {
                    newTab(QStringLiteral("Untitled 1.avs"), fn + QStringLiteral("()\n"));
                } else {
                    editor_->insertTextAtCursor(fn + QStringLiteral("()"));
                }
                editor_->focusEditor();
            });
    connect(&dlg, &PluginManagerDialog::autoloadDirAdded, this,
            [this, &dlg](const std::filesystem::path& dir) {
                tabs_->addAutoloadDir(dir);
                syncEditorAutoloadDirs();
                saveSettingsPatch([&dir](engine::AppSettings& s) {
                    if (std::find(s.paths.autoload_dirs.begin(), s.paths.autoload_dirs.end(), dir) ==
                        s.paths.autoload_dirs.end()) {
                        s.paths.autoload_dirs.push_back(dir);
                    }
                });
                dlg.setStatusNote(QStringLiteral("Added autoload directory — rescanning..."));
                rescanPluginCatalogAsync();
            });
    connect(&dlg, &PluginManagerDialog::filterDbImportRequested, this,
            [this, &dlg](const std::filesystem::path& file) {
                const std::size_t n = function_docs_.importAvsPmodFile(file);
                saveSettingsPatch([&file](engine::AppSettings& s) { s.paths.filter_db_path = file; });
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

SnapshotSaveChoice MainWindow::resolveSnapshotSaveChoice(
    const std::filesystem::path& raw_path, const QString& selected_filter, bool prefer_16bit) {
    SnapshotSaveChoice out;
    out.path = raw_path;

    auto formatFromFilter = [](const QString& filter) noexcept -> render::ImageExportFormat {
        if (filter.contains(QStringLiteral("TIFF"), Qt::CaseInsensitive) ||
            filter.contains(QStringLiteral(".tif"), Qt::CaseInsensitive)) {
            return render::ImageExportFormat::Tiff;
        }
        if (filter.contains(QStringLiteral("BMP"), Qt::CaseInsensitive) ||
            filter.contains(QStringLiteral(".bmp"), Qt::CaseInsensitive)) {
            return render::ImageExportFormat::Bmp;
        }
        if (filter.contains(QStringLiteral("JPEG"), Qt::CaseInsensitive) ||
            filter.contains(QStringLiteral(".jpg"), Qt::CaseInsensitive)) {
            return render::ImageExportFormat::Jpeg;
        }
        return render::ImageExportFormat::Png;
    };

    if (out.path.has_extension()) {
        std::string ext = out.path.extension().string();
        for (char& ch : ext) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        if (ext == ".png") {
            out.format = render::ImageExportFormat::Png;
        } else if (ext == ".tif" || ext == ".tiff") {
            out.format = render::ImageExportFormat::Tiff;
        } else if (ext == ".bmp") {
            out.format = render::ImageExportFormat::Bmp;
        } else if (ext == ".jpg" || ext == ".jpeg") {
            out.format = render::ImageExportFormat::Jpeg;
        } else {
            out.format = formatFromFilter(selected_filter);
        }
    } else {
        out.format = formatFromFilter(selected_filter);
        switch (out.format) {
            case render::ImageExportFormat::Tiff: out.path += ".tiff"; break;
            case render::ImageExportFormat::Bmp: out.path += ".bmp"; break;
            case render::ImageExportFormat::Jpeg: out.path += ".jpg"; break;
            case render::ImageExportFormat::Png:
            case render::ImageExportFormat::AutoFromExtension:
            default: out.path += ".png"; break;
        }
    }

    bool want_16 = prefer_16bit;
    if (selected_filter.contains(QStringLiteral("16-bit"), Qt::CaseInsensitive)) {
        want_16 = true;
    } else if (selected_filter.contains(QStringLiteral("8-bit"), Qt::CaseInsensitive)) {
        want_16 = false;
    }
    out.bit_depth = (want_16 && render::formatSupports16Bit(out.format))
                        ? render::ImageBitDepth::Bit16
                        : render::ImageBitDepth::Bit8;
    return out;
}

std::expected<void, QString> MainWindow::exportActiveFrameSnapshotSync(
    const std::filesystem::path& output_path, render::ImageBitDepth bit_depth,
    render::ImageExportFormat format) {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->last_frame || !d3d_device_) {
        return std::unexpected(QStringLiteral("No rendered frame available to export"));
    }
    auto res = render::exportFrameToFile(d3d_device_, *tab->last_frame, output_path,
                                         preview_->viewport()->viewportState().colorimetry,
                                         format, bit_depth);
    if (!res.has_value()) {
        return std::unexpected(QString::fromUtf8(res.error()));
    }
    return {};
}

void MainWindow::saveFrameSnapshotDialog() {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->last_frame || !d3d_device_) {
        return;
    }
    const int clip_bits = tab->last_frame->format.bits_per_component;
    const bool prefer_16bit =
        engine::resolveSnapshot16Bit(settings_.video.snapshot_bit_depth, clip_bits);

    const QString kPng8 = QStringLiteral("PNG Image \u2014 8-bit RGB (*.png)");
    const QString kPng16 = QStringLiteral("PNG Image \u2014 16-bit RGB (*.png)");
    const QString kTiff8 = QStringLiteral("TIFF Image \u2014 8-bit RGB (*.tiff *.tif)");
    const QString kTiff16 = QStringLiteral("TIFF Image \u2014 16-bit RGB (*.tiff *.tif)");
    const QString kBmp8 = QStringLiteral("BMP Image \u2014 8-bit RGB (*.bmp)");
    const QString kJpeg8 = QStringLiteral("JPEG Image \u2014 8-bit RGB (*.jpg *.jpeg)");
    const QString filters = QStringList{kPng8, kPng16, kTiff8, kTiff16, kBmp8, kJpeg8}
                                .join(QStringLiteral(";;"));

    QString selected_filter = prefer_16bit ? kPng16 : kPng8;
    const QString def_name = QStringLiteral("frame_%1.png").arg(tab->current_frame);
    const QString file = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Frame Snapshot"), def_name, filters, &selected_filter);
    if (file.isEmpty()) {
        return;
    }

    const auto choice = resolveSnapshotSaveChoice(std::filesystem::path(file.toStdWString()),
                                                  selected_filter, prefer_16bit);
    const bool is_16 = (choice.bit_depth == render::ImageBitDepth::Bit16);
    const QString depth_label =
        is_16 ? QStringLiteral("16-bit RGB") : QStringLiteral("8-bit RGB");
    const QString base_name = QString::fromStdWString(choice.path.filename().wstring());
    const auto colorimetry = preview_->viewport()->viewportState().colorimetry;

    if (is_16) {
        auto rendered = render::renderFrameToRgba16(d3d_device_, *tab->last_frame, colorimetry);
        if (!rendered.has_value()) {
            QMessageBox::warning(this, QStringLiteral("Snapshot Failed"),
                                 QString::fromUtf8(rendered.error()));
            return;
        }
        beginActivity("snapshot", QStringLiteral("Saving %1 (%2)...").arg(base_name, depth_label));
        bg_pool_.submit(
            engine::TaskPriority::Normal,
            [this, img = std::move(*rendered), choice, base_name, depth_label](std::stop_token) {
                auto res = render::exportRgba16ToFile(img.rgba16, img.width, img.height,
                                                      choice.path, choice.format);
                QMetaObject::invokeMethod(
                    this,
                    [this, res = std::move(res), base_name, depth_label]() {
                        endActivity("snapshot");
                        if (!res.has_value()) {
                            QMessageBox::warning(this, QStringLiteral("Snapshot Failed"),
                                                 QString::fromUtf8(res.error()));
                        } else {
                            flashStatusMessage(
                                QStringLiteral("Saved %1 (%2)").arg(base_name, depth_label));
                        }
                    },
                    Qt::QueuedConnection);
            });
        return;
    }

    auto rendered = render::renderFrameToRgba8(d3d_device_, *tab->last_frame, colorimetry);
    if (!rendered.has_value()) {
        QMessageBox::warning(this, QStringLiteral("Snapshot Failed"),
                             QString::fromUtf8(rendered.error()));
        return;
    }
    beginActivity("snapshot", QStringLiteral("Saving %1 (%2)...").arg(base_name, depth_label));
    bg_pool_.submit(
        engine::TaskPriority::Normal,
        [this, img = std::move(*rendered), choice, base_name, depth_label](std::stop_token) {
            auto res = render::exportRgba8ToFile(img.rgba8, img.width, img.height, choice.path,
                                                 choice.format);
            QMetaObject::invokeMethod(
                this,
                [this, res = std::move(res), base_name, depth_label]() {
                    endActivity("snapshot");
                    if (!res.has_value()) {
                        QMessageBox::warning(this, QStringLiteral("Snapshot Failed"),
                                             QString::fromUtf8(res.error()));
                    } else {
                        flashStatusMessage(
                            QStringLiteral("Saved %1 (%2)").arg(base_name, depth_label));
                    }
                },
                Qt::QueuedConnection);
        });
}

void MainWindow::quickSaveFramePng() {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->last_frame || !d3d_device_) {
        return;
    }
    const int clip_bits = tab->last_frame->format.bits_per_component;
    const bool use_16bit =
        engine::resolveSnapshot16Bit(settings_.video.snapshot_bit_depth, clip_bits);
    const QString depth_label =
        use_16bit ? QStringLiteral("16-bit RGB") : QStringLiteral("8-bit RGB");
    const auto colorimetry = preview_->viewport()->viewportState().colorimetry;

    std::filesystem::path dir;
    std::wstring stem = L"frame";
    if (!tab->file_path.empty()) {
        stem = tab->file_path.stem().wstring();
    }
    if (!settings_.paths.quick_save_dir.empty()) {
        dir = settings_.paths.quick_save_dir;
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
    } else if (!tab->file_path.empty()) {
        dir = tab->file_path.parent_path();
    } else {
        const QString pics = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        dir = pics.isEmpty() ? std::filesystem::current_path()
                             : std::filesystem::path(pics.toStdWString());
    }
    const QString fname =
        QStringLiteral("%1_frame_%2.png").arg(QString::fromStdWString(stem)).arg(tab->current_frame);
    const std::filesystem::path out_path = dir / fname.toStdWString();

    if (use_16bit) {
        auto rendered = render::renderFrameToRgba16(d3d_device_, *tab->last_frame, colorimetry);
        if (!rendered.has_value()) {
            flashStatusMessage(QStringLiteral("Quick save failed"));
            return;
        }
        beginActivity("snapshot", QStringLiteral("Saving %1 (%2)...").arg(fname, depth_label));
        bg_pool_.submit(
            engine::TaskPriority::Normal,
            [this, img = std::move(*rendered), out_path, fname, depth_label](std::stop_token) {
                auto res = render::exportRgba16ToFile(img.rgba16, img.width, img.height, out_path,
                                                      render::ImageExportFormat::Png);
                QMetaObject::invokeMethod(
                    this,
                    [this, res = std::move(res), fname, depth_label]() {
                        endActivity("snapshot");
                        if (res.has_value()) {
                            flashStatusMessage(
                                QStringLiteral("Quick-saved %1 (%2)").arg(fname, depth_label));
                        } else {
                            flashStatusMessage(QStringLiteral("Quick save failed: %1")
                                                   .arg(QString::fromUtf8(res.error())));
                        }
                    },
                    Qt::QueuedConnection);
            });
        return;
    }

    auto rendered = render::renderFrameToRgba8(d3d_device_, *tab->last_frame, colorimetry);
    if (!rendered.has_value()) {
        flashStatusMessage(QStringLiteral("Quick save failed"));
        return;
    }

    beginActivity("snapshot", QStringLiteral("Saving %1 (%2)...").arg(fname, depth_label));
    bg_pool_.submit(
        engine::TaskPriority::Normal,
        [this, img = std::move(*rendered), out_path, fname, depth_label](std::stop_token) {
            auto res = render::exportRgba8ToFile(img.rgba8, img.width, img.height, out_path,
                                                 render::ImageExportFormat::Png);
            QMetaObject::invokeMethod(
                this,
                [this, res = std::move(res), fname, depth_label]() {
                    endActivity("snapshot");
                    if (res.has_value()) {
                        flashStatusMessage(
                            QStringLiteral("Quick-saved %1 (%2)").arg(fname, depth_label));
                    } else {
                        flashStatusMessage(QStringLiteral("Quick save failed: %1")
                                               .arg(QString::fromUtf8(res.error())));
                    }
                },
                Qt::QueuedConnection);
        });
}

std::unique_ptr<QMenu> MainWindow::buildVideoContextMenu() {
    auto menu = std::make_unique<QMenu>(this);
    const auto st = preview_->viewport()->viewportState();
    const bool playing = (preview_->playback().state() == engine::PlaybackState::Playing);
    const int fps_step = std::max(1, static_cast<int>(std::lround(preview_->playback().nominalFps())));

    auto lblWith = [this](const QString& text, engine::ActionId id) {
        const QString sc = formatShortcutHint(settings_.keybindings, id);
        return sc.isEmpty() ? text : (text + QLatin1Char('\t') + sc);
    };

    // Playback & Navigation
    auto* act_play = menu->addAction(lblWith(
        playing ? QStringLiteral("Pause Video") : QStringLiteral("Play Video"),
        engine::ActionId::PreviewPlayPause));
    connect(act_play, &QAction::triggered, preview_, &PreviewPane::togglePlayback);

    auto* nav = menu->addMenu(QStringLiteral("Navigate"));
    connect(nav->addAction(lblWith(QStringLiteral("Previous Frame"), engine::ActionId::PreviewPrevFrame)),
            &QAction::triggered, this, [this]() { preview_->stepFrames(-1); });
    connect(nav->addAction(lblWith(QStringLiteral("Next Frame"), engine::ActionId::PreviewNextFrame)),
            &QAction::triggered, this, [this]() { preview_->stepFrames(1); });
    connect(nav->addAction(lblWith(QStringLiteral("Back 1 Second"), engine::ActionId::PreviewPrevSecond)),
            &QAction::triggered, this, [this, fps_step]() { preview_->stepFrames(-fps_step); });
    connect(nav->addAction(lblWith(QStringLiteral("Forward 1 Second"), engine::ActionId::PreviewNextSecond)),
            &QAction::triggered, this, [this, fps_step]() { preview_->stepFrames(fps_step); });
    nav->addSeparator();
    connect(nav->addAction(lblWith(QStringLiteral("First Frame"), engine::ActionId::PreviewFirstFrame)),
            &QAction::triggered, this, [this]() { preview_->jumpToFrame(0); });
    connect(nav->addAction(lblWith(QStringLiteral("Last Frame"), engine::ActionId::PreviewLastFrame)),
            &QAction::triggered, this, [this]() {
                preview_->jumpToFrame(std::max(0, preview_->timeline()->totalFrames() - 1));
            });
    nav->addSeparator();
    connect(nav->addAction(lblWith(QStringLiteral("Go to Frame..."), engine::ActionId::VideoGotoFrame)),
            &QAction::triggered, this, &MainWindow::gotoFrameDialog);

    auto* bms = menu->addMenu(QStringLiteral("Bookmarks"));
    connect(bms->addAction(lblWith(QStringLiteral("Toggle Bookmark"), engine::ActionId::VideoToggleBookmark)),
            &QAction::triggered, crop_trim_, &CropTrimPanel::toggleBookmarkAtCurrent);
    connect(bms->addAction(lblWith(QStringLiteral("Next Bookmark"), engine::ActionId::VideoNextBookmark)),
            &QAction::triggered, crop_trim_, &CropTrimPanel::jumpNextBookmark);
    connect(bms->addAction(lblWith(QStringLiteral("Previous Bookmark"), engine::ActionId::VideoPrevBookmark)),
            &QAction::triggered, crop_trim_, &CropTrimPanel::jumpPrevBookmark);

    menu->addSeparator();
    connect(menu->addAction(lblWith(QStringLiteral("Crop Editor..."), engine::ActionId::ToolsCropEditor)),
            &QAction::triggered, this, &MainWindow::openCropEditor);
    connect(menu->addAction(lblWith(QStringLiteral("Resize Calculator..."), engine::ActionId::ToolsResizeCalc)),
            &QAction::triggered, this, &MainWindow::openResizeCalculator);
    connect(menu->addAction(lblWith(QStringLiteral("Audio Trim Helper..."), engine::ActionId::ToolsAudioTrim)),
            &QAction::triggered, this, &MainWindow::openAudioTrimHelper);
    connect(menu->addAction(QStringLiteral("Trim && Bookmarks...")), &QAction::triggered, this,
            [this]() { drawer_->openPage(page_crop_trim_); });
    connect(menu->addAction(QStringLiteral("GPU Scopes...")), &QAction::triggered, this,
            [this]() { drawer_->openPage(page_scopes_); });

    menu->addSeparator();

    // Zoom submenu
    auto* zoom = menu->addMenu(QStringLiteral("Zoom"));
    connect(zoom->addAction(QStringLiteral("Fit to Window\tCtrl+1")), &QAction::triggered, this,
            [this]() { preview_->viewport()->setFitToWindow(); });
    for (int pct : {50, 100, 200, 400, 800}) {
        connect(zoom->addAction(QStringLiteral("%1%").arg(pct)), &QAction::triggered, this,
                [this, pct]() { preview_->viewport()->setZoomPercent(static_cast<double>(pct)); });
    }
    zoom->addSeparator();
    connect(zoom->addAction(QStringLiteral("Zoom In\t+")), &QAction::triggered, this,
            [this]() { preview_->viewport()->zoomByFactor(1.25); });
    connect(zoom->addAction(QStringLiteral("Zoom Out\t-")), &QAction::triggered, this,
            [this]() { preview_->viewport()->zoomByFactor(1.0 / 1.25); });

    // Display submenu (Matrix, Range, HDR Output, Tone Mapping, Channel, Flip, Overlays)
    auto* disp = menu->addMenu(QStringLiteral("Display"));
    auto* mat_menu = disp->addMenu(QStringLiteral("YUV \u2192 RGB Matrix"));
    auto* mat_grp = new QActionGroup(mat_menu);
    struct MatOpt {
        const char* label;
        render::ColorMatrix val;
    };
    for (const MatOpt& o : {MatOpt{"Auto (Frame Props)", render::ColorMatrix::Auto},
                            MatOpt{"BT.709 (HD)", render::ColorMatrix::Bt709},
                            MatOpt{"BT.601 (SD)", render::ColorMatrix::Bt601},
                            MatOpt{"BT.2020 NCL (UHD)", render::ColorMatrix::Bt2020Ncl},
                            MatOpt{"YCgCo", render::ColorMatrix::YCgCo},
                            MatOpt{"FCC", render::ColorMatrix::Fcc},
                            MatOpt{"SMPTE 240M", render::ColorMatrix::Smpte240M}}) {
        auto* a = mat_menu->addAction(QString::fromUtf8(o.label));
        a->setCheckable(true);
        a->setChecked(st.colorimetry.matrix == o.val);
        mat_grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, m = o.val]() {
            auto cur = preview_->viewport()->viewportState();
            cur.colorimetry.matrix = m;
            preview_->applyViewportState(cur);
        });
    }

    auto* rng_menu = disp->addMenu(QStringLiteral("Color Range"));
    auto* rng_grp = new QActionGroup(rng_menu);
    for (const auto& [lbl, val] : std::initializer_list<std::pair<const char*, render::ColorRange>>{
             {"Auto (Frame Props)", render::ColorRange::Auto},
             {"Limited (TV 16\u2013235)", render::ColorRange::Limited},
             {"Full (PC 0\u2013255)", render::ColorRange::Full}}) {
        auto* a = rng_menu->addAction(QString::fromUtf8(lbl));
        a->setCheckable(true);
        a->setChecked(st.colorimetry.range == val);
        rng_grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, val]() {
            auto cur = preview_->viewport()->viewportState();
            cur.colorimetry.range = val;
            preview_->applyViewportState(cur);
        });
    }

    auto* hdr_menu = disp->addMenu(QStringLiteral("HDR / Output Mode"));
    auto* hdr_grp = new QActionGroup(hdr_menu);
    for (const auto& [lbl, val] :
         std::initializer_list<std::pair<const char*, render::HdrOutputMode>>{
             {"Auto (SDR / Native HDR10)", render::HdrOutputMode::Auto},
             {"Force SDR (sRGB / Tone Map)", render::HdrOutputMode::ForceSdr},
             {"Force HDR10 Passthrough", render::HdrOutputMode::ForceHdr10}}) {
        auto* a = hdr_menu->addAction(QString::fromUtf8(lbl));
        a->setCheckable(true);
        a->setChecked(st.colorimetry.hdr_output_mode == val);
        hdr_grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, val]() {
            auto cur = preview_->viewport()->viewportState();
            cur.colorimetry.hdr_output_mode = val;
            preview_->applyViewportState(cur);
            updateStatusClipInfo();
        });
    }

    auto* tm_menu = disp->addMenu(QStringLiteral("HDR Tone Mapping"));
    auto* tm_grp = new QActionGroup(tm_menu);
    for (const auto& [lbl, val] : std::initializer_list<std::pair<const char*, render::ToneMapMode>>{
             {"BT.2390 Hermite", render::ToneMapMode::Bt2390},
             {"Hable Filmic", render::ToneMapMode::Hable},
             {"Reinhard", render::ToneMapMode::Reinhard},
             {"Hard Clip (Off)", render::ToneMapMode::Off}}) {
        auto* a = tm_menu->addAction(QString::fromUtf8(lbl));
        a->setCheckable(true);
        a->setChecked(st.colorimetry.tone_map == val);
        tm_grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, val]() {
            auto cur = preview_->viewport()->viewportState();
            cur.colorimetry.tone_map = val;
            preview_->applyViewportState(cur);
        });
    }

    auto* ch_menu = disp->addMenu(QStringLiteral("Channel View"));
    auto* ch_grp = new QActionGroup(ch_menu);
    for (const auto& [lbl, val] : std::initializer_list<std::pair<const char*, render::ChannelView>>{
             {"Composite", render::ChannelView::Composite},
             {"Y / R Plane", render::ChannelView::Plane0},
             {"U / G Plane", render::ChannelView::Plane1},
             {"V / B Plane", render::ChannelView::Plane2},
             {"Alpha Plane", render::ChannelView::Alpha}}) {
        auto* a = ch_menu->addAction(QString::fromUtf8(lbl));
        a->setCheckable(true);
        a->setChecked(st.colorimetry.channel_view == val);
        ch_grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, val]() {
            auto cur = preview_->viewport()->viewportState();
            cur.colorimetry.channel_view = val;
            preview_->applyViewportState(cur);
        });
    }

    auto* flip_menu = disp->addMenu(QStringLiteral("Flip"));
    auto* act_flip_v = flip_menu->addAction(QStringLiteral("Flip Vertically"));
    act_flip_v->setCheckable(true);
    act_flip_v->setChecked(st.flip_vertical);
    connect(act_flip_v, &QAction::toggled, this, [this](bool on) {
        auto cur = preview_->viewport()->viewportState();
        cur.flip_vertical = on;
        preview_->applyViewportState(cur);
    });
    auto* act_flip_h = flip_menu->addAction(QStringLiteral("Flip Horizontally"));
    act_flip_h->setCheckable(true);
    act_flip_h->setChecked(st.flip_horizontal);
    connect(act_flip_h, &QAction::toggled, this, [this](bool on) {
        auto cur = preview_->viewport()->viewportState();
        cur.flip_horizontal = on;
        preview_->applyViewportState(cur);
    });

    disp->addSeparator();
    auto* act_grid = disp->addAction(QStringLiteral("Pixel Grid (>= 800%)"));
    act_grid->setCheckable(true);
    act_grid->setChecked(st.show_pixel_grid);
    connect(act_grid, &QAction::toggled, this, [this](bool on) {
        auto cur = preview_->viewport()->viewportState();
        cur.show_pixel_grid = on;
        preview_->applyViewportState(cur);
    });
    auto* act_alpha = disp->addAction(QStringLiteral("Alpha Checkerboard"));
    act_alpha->setCheckable(true);
    act_alpha->setChecked(st.colorimetry.show_alpha_checkerboard);
    connect(act_alpha, &QAction::toggled, this, [this](bool on) {
        auto cur = preview_->viewport()->viewportState();
        cur.colorimetry.show_alpha_checkerboard = on;
        preview_->applyViewportState(cur);
    });

    // Compare submenu
    auto* cmp = menu->addMenu(QStringLiteral("Compare"));
    connect(cmp->addAction(QStringLiteral("Pin Active Tab as Compare B")), &QAction::triggered,
            this, &MainWindow::pinActiveTabAsCompare);
    connect(cmp->addAction(QStringLiteral("Clear Compare B")), &QAction::triggered, this,
            &MainWindow::clearCompareTab);
    cmp->addSeparator();
    auto* cmp_grp = new QActionGroup(cmp);
    for (const auto& [lbl, val] : std::initializer_list<std::pair<const char*, render::CompareMode>>{
             {"Single", render::CompareMode::Single},
             {"Split Wipe", render::CompareMode::SplitWipe},
             {"Side-by-Side", render::CompareMode::SideBySide},
             {"Difference Heatmap", render::CompareMode::DiffHeatmap}}) {
        auto* a = cmp->addAction(QString::fromUtf8(lbl));
        a->setCheckable(true);
        a->setChecked(st.compare_mode == val);
        cmp_grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, val]() { setCompareMode(val); });
    }
    cmp->addSeparator();
    auto* act_horiz = cmp->addAction(QStringLiteral("Horizontal Split Wipe"));
    act_horiz->setCheckable(true);
    act_horiz->setChecked(st.split_orientation == render::SplitOrientation::Horizontal);
    connect(act_horiz, &QAction::triggered, this,
            [this]() { preview_->viewport()->toggleSplitOrientation(); });
    auto* act_swap = cmp->addAction(QStringLiteral("Swap Compare A && B"));
    act_swap->setCheckable(true);
    act_swap->setChecked(st.split_swap);
    connect(act_swap, &QAction::triggered, this,
            [this]() { preview_->viewport()->toggleSplitSwap(); });
    connect(cmp->addAction(QStringLiteral("Center Split Wipe (50%)")), &QAction::triggered, this,
            [this]() { preview_->viewport()->resetSplitWipeCenter(); });
    auto* gain_menu = cmp->addMenu(QStringLiteral("Difference Gain"));
    auto* gain_grp = new QActionGroup(gain_menu);
    for (int g : {4, 8, 16, 32}) {
        auto* ga = gain_menu->addAction(QStringLiteral("%1\u00D7").arg(g));
        ga->setCheckable(true);
        ga->setChecked(static_cast<int>(std::lround(st.diff_gain)) == g);
        gain_grp->addAction(ga);
        connect(ga, &QAction::triggered, this,
                [this, g]() { preview_->viewport()->setDiffGain(static_cast<float>(g)); });
    }

    menu->addSeparator();

    // Snapshot & Clipboard
    int clip_bits = 8;
    if (const auto* active_tab = tabs_->activeTab(); active_tab != nullptr) {
        if (active_tab->last_frame) {
            clip_bits = active_tab->last_frame->format.bits_per_component;
        } else if (active_tab->clip_info.has_value()) {
            clip_bits = active_tab->clip_info->format.bits_per_component;
        }
    }
    const bool quick_16 =
        engine::resolveSnapshot16Bit(settings_.video.snapshot_bit_depth, clip_bits);

    connect(menu->addAction(lblWith(QStringLiteral("Save Frame As..."), engine::ActionId::FileSaveSnapshot)),
            &QAction::triggered, this, &MainWindow::saveFrameSnapshotDialog);
    connect(menu->addAction(quick_16 ? QStringLiteral("Quick Save PNG (16-bit RGB)")
                                     : QStringLiteral("Quick Save PNG (8-bit RGB)")),
            &QAction::triggered, this, &MainWindow::quickSaveFramePng);
    auto* depth_menu = menu->addMenu(QStringLiteral("Snapshot Bit Depth"));
    auto* depth_grp = new QActionGroup(depth_menu);
    for (const auto& [lbl, val] :
         std::initializer_list<std::pair<const char*, engine::SnapshotBitDepth>>{
             {"Auto (Match Clip: 8-bit / 16-bit)", engine::SnapshotBitDepth::Auto},
             {"8-bit RGB", engine::SnapshotBitDepth::Bit8},
             {"16-bit RGB (PNG / TIFF)", engine::SnapshotBitDepth::Bit16}}) {
        auto* a = depth_menu->addAction(QString::fromUtf8(lbl));
        a->setCheckable(true);
        a->setChecked(settings_.video.snapshot_bit_depth == val);
        depth_grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, val]() {
            saveSettingsPatch([val](engine::AppSettings& s) { s.video.snapshot_bit_depth = val; });
        });
    }
    connect(menu->addAction(lblWith(QStringLiteral("Copy Frame to Clipboard"), engine::ActionId::FileCopyFrame)),
            &QAction::triggered, this, &MainWindow::copyFrameToClipboard);

    menu->addSeparator();

    // Preview & Memory
    connect(menu->addAction(lblWith(QStringLiteral("Refresh Preview"), engine::ActionId::FileReload)),
            &QAction::triggered, this, &MainWindow::reloadActiveTab);
    connect(menu->addAction(QStringLiteral("Clear Frame Cache")), &QAction::triggered, this,
            [this]() {
                tabs_->clearActiveCache();
                flashStatusMessage(QStringLiteral("Cleared frame cache"));
            });
    connect(menu->addAction(QStringLiteral("Release All Videos from Cache")), &QAction::triggered,
            this, [this]() {
                tabs_->clearAllCaches();
                flashStatusMessage(QStringLiteral("Released all cached frames"));
            });
    if (auto* active_tab = tabs_->activeTab()) {
        const bool is_isolated =
            (active_tab->isolation_mode == engine::PluginIsolationMode::OutOfProcess);
        auto* act_iso = menu->addAction(QStringLiteral("Isolate Tab in Worker Process"));
        act_iso->setCheckable(true);
        act_iso->setChecked(is_isolated);
        connect(act_iso, &QAction::triggered, this, [this](bool on) {
            if (isEmptyState()) return;
            tabs_->setTabIsolationMode(tabs_->activeIndex(),
                                       on ? engine::PluginIsolationMode::OutOfProcess
                                          : engine::PluginIsolationMode::InProcess);
            if (act_isolate_tab_ != nullptr && act_respawn_worker_ != nullptr) {
                const QSignalBlocker b(act_isolate_tab_);
                act_isolate_tab_->setChecked(on);
                act_respawn_worker_->setEnabled(on);
            }
            updateStatusClipInfo();
        });
        if (is_isolated) {
            connect(menu->addAction(QStringLiteral("Restart Isolated Worker")), &QAction::triggered,
                    this, [this]() {
                        if (!isEmptyState()) {
                            tabs_->respawnTabWorker(tabs_->activeIndex());
                        }
                    });
        }
    }

    menu->addSeparator();

    // Info & Inspection
    connect(menu->addAction(QStringLiteral("Frame Properties && Clip Info")), &QAction::triggered,
            this, [this]() { drawer_->openPage(page_inspector_); });
    connect(menu->addAction(QStringLiteral("Dump Filter Graph")), &QAction::triggered, this,
            [this]() {
                drawer_->openPage(page_diagnostics_);
                requestFilterGraphAsync(0);
            });
    connect(menu->addAction(QStringLiteral("Copy Frame Number && Timecode")), &QAction::triggered,
            this, [this]() {
                const int f = preview_->timeline()->currentFrame();
                const QString tc = preview_->transport()->currentTimecode();
                if (auto* cb = QApplication::clipboard()) {
                    cb->setText(QStringLiteral("Frame %1 (%2)").arg(f).arg(tc));
                    flashStatusMessage(QStringLiteral("Copied: Frame %1 (%2)").arg(f).arg(tc));
                }
            });

    menu->addSeparator();
    connect(menu->addAction(lblWith(QStringLiteral("Settings..."), engine::ActionId::EditSettings)),
            &QAction::triggered, this, [this]() { openSettingsDialog(SettingsPage::Video); });

    return menu;
}

void MainWindow::showVideoContextMenu(const QPoint& global_pos) {
    auto menu = buildVideoContextMenu();
    menu->exec(global_pos);
}

void MainWindow::pinActiveTabAsCompare() {
    if (isEmptyState()) {
        return;
    }
    tabs_->setCompareIndex(tabs_->activeIndex());
    if (auto* ctab = tabs_->compareTab()) {
        if (ctab->last_frame) {
            preview_->presentCompareFrame(ctab->last_frame);
        }
        syncCompareLabels();
        flashStatusMessage(QStringLiteral("Pinned %1 as Compare B").arg(ctab->title));
    }
}

void MainWindow::clearCompareTab() {
    tabs_->setCompareIndex(-1);
    preview_->clearCompareFrame();
    auto cur = preview_->viewport()->viewportState();
    cur.compare_mode = render::CompareMode::Single;
    cur.split_swap = false;
    preview_->applyViewportState(cur);
    syncCompareLabels();
    flashStatusMessage(QStringLiteral("Cleared Compare B"));
}

void MainWindow::setCompareMode(render::CompareMode mode) {
    if (mode != render::CompareMode::Single && tabs_->compareTab() == nullptr) {
        if (tabs_->count() >= 2) {
            const int other = (tabs_->activeIndex() == 0) ? 1 : 0;
            tabs_->setCompareIndex(other);
            if (auto* ctab = tabs_->compareTab(); ctab && ctab->last_frame) {
                preview_->presentCompareFrame(ctab->last_frame);
            }
            syncCompareLabels();
        } else {
            flashStatusMessage(QStringLiteral("Open a second tab or pin Compare B to compare"));
        }
    }
    auto cur = preview_->viewport()->viewportState();
    cur.compare_mode = mode;
    preview_->applyViewportState(cur);
    syncCompareLabels();
}

void MainWindow::syncCompareLabels() {
    const auto* active = tabs_->activeTab();
    const auto* cmp = tabs_->compareTab();
    preview_->viewport()->setCompareLabels(active ? active->title : QStringLiteral("Tab A"),
                                           cmp ? cmp->title : QStringLiteral("Compare B"));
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

void MainWindow::openCropEditor() {
    if (isEmptyState()) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->clip_info.has_value()) {
        flashStatusMessage(QStringLiteral("No active video clip for Crop Editor"));
        return;
    }

    const bool created = (crop_editor_ == nullptr);
    if (created) {
        crop_editor_ = new CropEditorDialog(theme_, this);
        connect(crop_editor_, &CropEditorDialog::marginsChanged, this,
                [this](const engine::CropMargins& m) {
                    auto ov = preview_->viewport()->cropOverlay();
                    ov.enabled = true;
                    ov.left = m.left;
                    ov.top = m.top;
                    ov.right = m.right;
                    ov.bottom = m.bottom;
                    preview_->viewport()->setCropOverlay(ov);
                });
        connect(crop_editor_, &CropEditorDialog::autocropRequested, this,
                &MainWindow::startAsyncAutocrop);
        connect(crop_editor_, &CropEditorDialog::autocropCancelRequested, this,
                &MainWindow::cancelAsyncAutocrop);
        connect(crop_editor_, &CropEditorDialog::applyRequested, this,
                &MainWindow::applyCropFromEditor);
        connect(crop_editor_, &CropEditorDialog::dialogClosed, this, [this]() {
            cancelAsyncAutocrop();
            preview_->viewport()->setCropInteractive(false);
        });
    }

    const bool was_visible = crop_editor_->isVisible();
    syncCropEditorContext();
    if (!was_visible) {
        crop_editor_->setMargins(engine::CropMargins{}, /*emit_signal=*/false);
        crop_editor_->setAutocropBusy(false);
        render::CropOverlayState ov;
        ov.enabled = true;
        preview_->viewport()->setCropInteractive(true);
        preview_->viewport()->setCropOverlay(ov);

        // Position floating dialog centered over the lower video preview area
        crop_editor_->adjustSize();
        const QPoint vp_tl = preview_->viewport()->mapToGlobal(QPoint(0, 0));
        const QSize vp_sz = preview_->viewport()->size();
        const QSize dlg_sz = crop_editor_->sizeHint();
        int x = vp_tl.x() + (vp_sz.width() - dlg_sz.width()) / 2;
        int y = vp_tl.y() + std::max(16, (vp_sz.height() - dlg_sz.height()) * 2 / 3);
        if (QScreen* scr = QGuiApplication::screenAt(vp_tl)) {
            const QRect avail = scr->availableGeometry();
            x = std::clamp(x, avail.left() + 8,
                           std::max(avail.left() + 8, avail.right() - dlg_sz.width() - 8));
            y = std::clamp(y, avail.top() + 8,
                           std::max(avail.top() + 8, avail.bottom() - dlg_sz.height() - 8));
        }
        crop_editor_->move(x, y);
    }

    crop_editor_->show();
    crop_editor_->raise();
    crop_editor_->activateWindow();
}

void MainWindow::closeCropEditor() {
    cancelAsyncAutocrop();
    preview_->viewport()->setCropInteractive(false);
    if (crop_editor_ != nullptr && crop_editor_->isVisible()) {
        crop_editor_->hide();
    }
}

void MainWindow::syncCropEditorContext() {
    if (crop_editor_ == nullptr) {
        return;
    }
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->clip_info.has_value()) {
        if (crop_editor_->isVisible()) {
            closeCropEditor();
        }
        return;
    }
    const auto& ci = *tab->clip_info;
    crop_editor_->setClipContext(ci.width, ci.height, ci.num_frames, ci.format);
    if (crop_editor_->isVisible()) {
        const auto m = crop_editor_->margins();
        auto ov = preview_->viewport()->cropOverlay();
        ov.enabled = true;
        ov.left = m.left;
        ov.top = m.top;
        ov.right = m.right;
        ov.bottom = m.bottom;
        preview_->viewport()->setCropOverlay(ov);
    }
}

void MainWindow::cancelAsyncAutocrop() {
    if (autocrop_cancel_) {
        autocrop_cancel_->store(true, std::memory_order_release);
        autocrop_cancel_.reset();
    }
    ++autocrop_generation_;
    endActivity("autocrop");
    if (crop_editor_ != nullptr && crop_editor_->isAutocropBusy()) {
        crop_editor_->setAutocropBusy(false, QStringLiteral("Auto-crop cancelled"));
    }
}

void MainWindow::startAsyncAutocrop(int mod_align, int sample_count) {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr || !tab->scheduler || !tab->clip_info.has_value()) {
        return;
    }
    cancelAsyncAutocrop();

    auto cancel_flag = std::make_shared<std::atomic<bool>>(false);
    autocrop_cancel_ = cancel_flag;
    const std::uint64_t gen = ++autocrop_generation_;

    auto sched = tab->scheduler;
    const std::uint64_t rev = sched->activeRevision();
    const avs::ClipInfo ci = *tab->clip_info;
    const std::vector<int> frames =
        engine::selectSampleFrames(ci.num_frames, sample_count, tab->current_frame);
    if (frames.empty()) {
        return;
    }

    const int total = static_cast<int>(frames.size());
    if (crop_editor_ != nullptr) {
        crop_editor_->setAutocropBusy(true, QStringLiteral("Analyzing 0 / %1 frames...").arg(total));
    }
    beginActivity("autocrop", QStringLiteral("Auto-cropping (0/%1)...").arg(total), /*delay_ms=*/0,
                  /*progress_pct=*/0);

    bg_pool_.submit(
        engine::TaskPriority::Normal,
        [this, sched = std::move(sched), cancel_flag = std::move(cancel_flag), frames, ci, rev,
         mod_align, gen, total](std::stop_token stop) {
            std::vector<engine::FrameCropSample> samples;
            samples.reserve(frames.size());

            for (int i = 0; i < total; ++i) {
                if (stop.stop_requested() || cancel_flag->load(std::memory_order_acquire)) {
                    return;
                }
                auto frame_res = sched->fetchFrameForAnalysis(frames[static_cast<std::size_t>(i)], rev);
                if (stop.stop_requested() || cancel_flag->load(std::memory_order_acquire)) {
                    return;
                }
                if (frame_res.has_value() && *frame_res) {
                    samples.push_back(engine::analyzeFrameCrop(**frame_res));
                }
                const int done = i + 1;
                const int pct = (done * 100) / std::max(1, total);
                QMetaObject::invokeMethod(
                    this,
                    [this, cancel_flag, gen, done, total, pct]() {
                        if (gen != autocrop_generation_ ||
                            cancel_flag->load(std::memory_order_acquire)) {
                            return;
                        }
                        beginActivity("autocrop",
                                      QStringLiteral("Auto-cropping (%1/%2)...").arg(done).arg(total),
                                      /*delay_ms=*/0, pct);
                        if (crop_editor_ != nullptr) {
                            crop_editor_->setAutocropBusy(
                                true,
                                QStringLiteral("Analyzing %1 / %2 frames...").arg(done).arg(total));
                        }
                    },
                    Qt::QueuedConnection);
            }

            const auto summary = engine::combineAutocropSamples(samples, ci.width, ci.height,
                                                                mod_align, ci.format);
            QMetaObject::invokeMethod(
                this,
                [this, cancel_flag, gen, summary]() {
                    if (gen != autocrop_generation_ ||
                        cancel_flag->load(std::memory_order_acquire)) {
                        return;
                    }
                    autocrop_cancel_.reset();
                    endActivity("autocrop");
                    if (crop_editor_ == nullptr) {
                        return;
                    }
                    if (summary.valid) {
                        crop_editor_->setMargins(summary.margins, /*emit_signal=*/true);
                        const QString call =
                            QString::fromStdString(engine::formatCropCall(summary.margins));
                        crop_editor_->setAutocropBusy(
                            false,
                            QStringLiteral("Detected %1 (%2/%3 frames)")
                                .arg(call)
                                .arg(summary.content_frames)
                                .arg(summary.analyzed_frames));
                        render::AutocropRect rect;
                        rect.left = summary.margins.left;
                        rect.top = summary.margins.top;
                        rect.right = summary.margins.right;
                        rect.bottom = summary.margins.bottom;
                        rect.frame_width = summary.frame_width;
                        rect.frame_height = summary.frame_height;
                        rect.valid = true;
                        crop_trim_->applyAutocropRect(rect);
                        flashStatusMessage(QStringLiteral("Auto-crop: %1").arg(call));
                    } else {
                        crop_editor_->setAutocropBusy(
                            false, QStringLiteral("No active picture detected in sampled frames"));
                        flashStatusMessage(QStringLiteral("Auto-crop: sampled frames were black"));
                    }
                },
                Qt::QueuedConnection);
        });
}

void MainWindow::applyCropFromEditor(const engine::CropMargins& margins,
                                     engine::CropInsertMode mode) {
    auto* tab = tabs_->activeTab();
    if (tab == nullptr) {
        closeCropEditor();
        return;
    }

    const std::string cur_script = editor_->utf8Text();
    const std::size_t cursor_off = editor_->editor()->cursorByteOffset();
    const auto edit = engine::applyCropCommandToScript(cur_script, cursor_off, margins, mode);
    const QString stmt = QString::fromStdString(edit.crop_statement);

    if (mode == engine::CropInsertMode::CopyToClipboard) {
        if (auto* cb = QApplication::clipboard()) {
            cb->setText(stmt);
        }
        closeCropEditor();
        flashStatusMessage(QStringLiteral("Copied %1 to clipboard").arg(stmt));
        return;
    }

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

    closeCropEditor();
    reloadActiveTab();
    flashStatusMessage(edit.replaced_existing ? QStringLiteral("Updated existing %1").arg(stmt)
                                              : QStringLiteral("Applied %1").arg(stmt));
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
    if (playing) {
        stopAudioTrimLoop();
    }
    if (!playing) {
        if (!audio_loop_active_) {
            audio_engine_.stop();
        }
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
    (void)engine::SessionStore::save(sessionFilePath(), snap);
}

bool MainWindow::restoreSessionSnapshot() {
    auto loaded = engine::SessionStore::load(sessionFilePath());
    if (!loaded.has_value()) {
        return false;
    }
    for (const auto& d : loaded->autoload_dirs) {
        tabs_->addAutoloadDir(d);
    }
    if (!options_.theme_override && !settings_file_existed_on_startup_) {
        theme_ = loaded->dark_theme ? AppTheme::Dark : AppTheme::Light;
    }
    if (loaded->tabs.empty()) {
        enterEmptyState();
        return true;
    }
    exitEmptyState();
    for (const auto& st : loaded->tabs) {
        std::string script_utf8 = st.script_text;
        std::optional<QString> pending_disk;
        if (!st.file_path.empty()) {
            if (auto disk_bytes = engine::ScriptFileWatcher::readFileBytesShared(st.file_path)) {
                script_watcher_.recordDiskContent(st.file_path, *disk_bytes);
                if (!st.dirty && settings_.editor.auto_reload_external_changes) {
                    script_utf8 = *disk_bytes;
                } else if (st.dirty && *disk_bytes != st.script_text) {
                    pending_disk = QString::fromUtf8(*disk_bytes);
                }
            }
        }
        const QString script_q = QString::fromUtf8(script_utf8);
        const int idx = tabs_->createTab(QString::fromUtf8(st.title), script_q, st.file_path);
        if (auto* tab = tabs_->tabAt(idx)) {
            tab->current_frame = st.current_frame;
            tab->dirty = st.dirty;
            if (pending_disk.has_value()) {
                tab->pending_external_script = pending_disk;
                tab->pending_external_conflict = true;
            }
            updateTabImports(*tab);
        }
        {
            const QSignalBlocker b(tab_bar_);
            tab_bar_->addTab(QString::fromUtf8(st.title));
            attachTabCloseButton(idx);
            refreshTabTitle(idx);
        }
        tabs_->compileTab(idx, script_q);
    }
    syncWatchedScriptFiles();
    const int target_idx = std::clamp(loaded->active_tab_index, 0, tabs_->count() - 1);
    {
        const QSignalBlocker b(tab_bar_);
        tab_bar_->setCurrentIndex(target_idx);
    }
    refreshTabTooltips();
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
    if (tab == nullptr) {
        status_clip_->setText(QStringLiteral("  \u2022  No scripts open"));
        return;
    }
    if (!tab->clip_info.has_value()) {
        status_clip_->setText(tab->script_text.trimmed().isEmpty()
                                  ? QStringLiteral("  \u2022  Empty script")
                                  : QStringLiteral("  \u2022  No video clip"));
        return;
    }
    const auto& ci = *tab->clip_info;
    const QString hdr =
        preview_->viewport()->isHdrOutputActive() ? QStringLiteral(" \u2022 HDR10") : QString();
    const QString iso = (tab->isolation_mode == engine::PluginIsolationMode::OutOfProcess)
                            ? QStringLiteral(" \u2022 Isolated")
                            : QString();
    status_clip_->setText(
        QStringLiteral("  \u2022  %1\u00D7%2 \u2022 %3 \u2022 %4 fps \u2022 %5 frames%6%7")
            .arg(ci.width)
            .arg(ci.height)
            .arg(QString::fromUtf8(ci.format.name.data(),
                                   static_cast<qsizetype>(ci.format.name.size())))
            .arg(ci.fps(), 0, 'f', 3)
            .arg(ci.num_frames)
            .arg(hdr, iso));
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
