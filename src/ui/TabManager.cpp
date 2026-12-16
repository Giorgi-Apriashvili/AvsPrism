#include "ui/TabManager.h"
#include "engine/InProcessSession.h"
#include "engine/OutOfProcessSession.h"

#include <QMetaObject>

#include <algorithm>

namespace avsprism::ui {

TabManager::TabManager(std::shared_ptr<avs::AvsLibrary> library, QObject* parent)
    : QObject(parent), library_(std::move(library)) {}

TabManager::~TabManager() {
    beginShutdownAll();
    for (auto& t : tabs_) {
        if (t && t->scheduler) {
            t->scheduler->shutdown();
        }
    }
    tabs_.clear();
    closing_workers_.clear();
}

void TabManager::pruneFinishedClosingWorkers() {
    auto it = std::remove_if(closing_workers_.begin(), closing_workers_.end(),
                             [](const ClosingWorker& cw) {
                                 return !cw.finished ||
                                        cw.finished->load(std::memory_order_acquire);
                             });
    closing_workers_.erase(it, closing_workers_.end());
}

void TabManager::enqueueAsyncShutdown(std::shared_ptr<engine::FrameScheduler> sched) {
    if (!sched) {
        return;
    }
    pruneFinishedClosingWorkers();
    sched->requestStop();
    auto done = std::make_shared<std::atomic<bool>>(false);
    closing_workers_.push_back(ClosingWorker{
        .finished = done,
        .thread = std::jthread([s = std::move(sched), done]() mutable {
            s->shutdown();
            s.reset();
            done->store(true, std::memory_order_release);
        }),
    });
}

void TabManager::beginShutdownAll() {
    pruneFinishedClosingWorkers();
    for (auto& t : tabs_) {
        if (!t) {
            continue;
        }
        t->last_frame.reset();
        if (t->cache) {
            t->cache->clear();
        }
        if (t->scheduler) {
            t->scheduler->requestStop();
        }
    }
}

bool TabManager::shutdownForProcessExit(std::chrono::milliseconds timeout) {
    beginShutdownAll();
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    bool all_clean = true;

    for (auto& t : tabs_) {
        if (!t || !t->scheduler) {
            continue;
        }
        const auto now = std::chrono::steady_clock::now();
        const auto rem = (now < deadline)
                             ? std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
                             : std::chrono::milliseconds(0);
        if (t->scheduler->waitForStop(rem)) {
            t->scheduler.reset();
        } else {
            // Leave wedged native plugin worker detached right before TerminateProcess.
            (void)new std::shared_ptr<engine::FrameScheduler>(std::move(t->scheduler));
            all_clean = false;
        }
    }
    tabs_.clear();
    active_index_ = -1;
    compare_index_ = -1;

    pruneFinishedClosingWorkers();
    while (!closing_workers_.empty() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        pruneFinishedClosingWorkers();
    }
    if (!closing_workers_.empty()) {
        for (auto& cw : closing_workers_) {
            (void)new ClosingWorker(std::move(cw));
        }
        closing_workers_.clear();
        all_clean = false;
    }
    return all_clean;
}

int TabManager::createTab(const QString& title, const QString& initial_script,
                          const std::filesystem::path& file_path) {
    auto tab = std::make_unique<ScriptTab>();
    tab->id = next_tab_id_++;
    tab->title = title;
    tab->file_path = file_path;
    tab->script_text = initial_script;
    tab->isolation_mode = default_isolation_;
    tab->cache = std::make_shared<engine::FrameCache>(
        static_cast<std::size_t>(std::clamp(cache_mb_, 64, 8192)) * 1024ULL * 1024ULL);

    attachScheduler(*tab);

    tabs_.push_back(std::move(tab));
    const int new_index = static_cast<int>(tabs_.size()) - 1;
    if (active_index_ < 0) {
        active_index_ = new_index;
    }
    return new_index;
}

void TabManager::attachScheduler(ScriptTab& tab) {
    std::unique_ptr<engine::ISessionBackend> backend;
    const int tid = tab.id;
    if (tab.isolation_mode == engine::PluginIsolationMode::OutOfProcess) {
        engine::OutOfProcessSessionConfig cfg;
        cfg.avs_dll_path = avs_dll_path_;
        cfg.auto_respawn = auto_respawn_worker_;
        cfg.on_worker_crashed = [this, tid](const engine::WorkerCrashEvent& ev) {
            QMetaObject::invokeMethod(
                this,
                [this, tid, ev]() {
                    if (auto* t = findById(tid)) {
                        t->worker_crash_count = ev.crash_count;
                        t->worker_crashed = true;
                        t->worker_auto_respawned = ev.auto_respawned;
                        t->worker_crash_detail = QString::fromUtf8(ev.detail);
                        emit tabWorkerCrashed(tid, ev);
                    }
                },
                Qt::QueuedConnection);
        };
        backend = std::make_unique<engine::OutOfProcessSession>(std::move(cfg));
    } else if (library_) {
        backend = std::make_unique<engine::InProcessSession>(library_);
    }

    if (!backend) {
        return;
    }

    tab.scheduler =
        std::make_shared<engine::FrameScheduler>(std::move(backend), tab.cache, sched_config_);
    if (!autoload_dirs_.empty()) {
        tab.scheduler->setAutoloadDirs(autoload_dirs_);
    }

    tab.scheduler->setCallbacks({
        .on_compiled =
            [this, tid](std::uint64_t,
                        std::expected<engine::CompileOutcome, avs::ScriptError> res) {
                QMetaObject::invokeMethod(
                    this,
                    [this, tid, res = std::move(res)]() mutable {
                        auto* t = findById(tid);
                        if (t == nullptr) {
                            return;
                        }
                        if (res.has_value()) {
                            t->clip_info = res->clip_info;
                            t->last_error.reset();
                            t->worker_crashed = false;
                            t->worker_crash_detail.clear();
                            emit tabCompiled(tid, *res);
                        } else {
                            t->clip_info.reset();
                            t->last_error = res.error();
                            emit tabCompileFailed(tid, res.error());
                        }
                    },
                    Qt::QueuedConnection);
            },
        .on_frame_ready =
            [this, tid](engine::FrameDelivery delivery) {
                QMetaObject::invokeMethod(
                    this,
                    [this, tid, delivery = std::move(delivery)]() mutable {
                        auto* t = findById(tid);
                        if (t == nullptr) {
                            return;
                        }
                        t->current_frame = delivery.frame_number;
                        t->last_frame = delivery.frame;
                        t->last_error.reset();
                        emit tabFrameReady(tid, delivery);
                    },
                    Qt::QueuedConnection);
            },
        .on_frame_error =
            [this, tid](std::uint64_t, std::uint64_t, int frame, avs::ScriptError err) {
                QMetaObject::invokeMethod(
                    this,
                    [this, tid, frame, err = std::move(err)]() mutable {
                        auto* t = findById(tid);
                        if (t == nullptr) {
                            return;
                        }
                        t->last_error = err;
                        emit tabFrameError(tid, frame, err);
                    },
                    Qt::QueuedConnection);
            },
        .on_cache_updated =
            [this, tid](std::uint64_t) {
                QMetaObject::invokeMethod(
                    this, [this, tid]() { emit tabCacheUpdated(tid); }, Qt::QueuedConnection);
            },
        .on_activity =
            [this, tid](engine::SchedulerActivityEvent ev) {
                QMetaObject::invokeMethod(
                    this,
                    [this, tid, ev]() {
                        if (auto* t = findById(tid)) {
                            t->activity = ev.kind;
                            t->busy_frame = ev.frame_number;
                            emit tabActivityChanged(tid, ev.kind, ev.frame_number);
                        }
                    },
                    Qt::QueuedConnection);
            },
    });
}

void TabManager::closeTab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) {
        return;
    }
    auto doomed_sched = std::move(tabs_[static_cast<std::size_t>(index)]->scheduler);
    if (tabs_[static_cast<std::size_t>(index)]->cache) {
        tabs_[static_cast<std::size_t>(index)]->cache->clear();
    }
    if (doomed_sched) {
        // Shut down off the UI thread so closing a tab mid-indexing/rendering never freezes the UI.
        enqueueAsyncShutdown(std::move(doomed_sched));
    }
    tabs_.erase(tabs_.begin() + index);

    if (compare_index_ == index) {
        compare_index_ = -1;
    } else if (compare_index_ > index) {
        --compare_index_;
    }

    if (tabs_.empty()) {
        active_index_ = -1;
    } else if (index < active_index_) {
        --active_index_;
    } else if (active_index_ >= static_cast<int>(tabs_.size())) {
        active_index_ = static_cast<int>(tabs_.size()) - 1;
    }
}

void TabManager::setActiveIndex(int index) {
    if (index >= 0 && index < static_cast<int>(tabs_.size())) {
        active_index_ = index;
    }
}

void TabManager::setCompareIndex(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) {
        compare_index_ = -1;
    } else {
        compare_index_ = index;
    }
}

ScriptTab* TabManager::tabAt(int index) noexcept {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) {
        return nullptr;
    }
    return tabs_[static_cast<std::size_t>(index)].get();
}

ScriptTab* TabManager::activeTab() noexcept {
    return tabAt(active_index_);
}

ScriptTab* TabManager::compareTab() noexcept {
    return tabAt(compare_index_);
}

void TabManager::compileTab(int index, const QString& script_text) {
    auto* tab = tabAt(index);
    if (tab == nullptr) {
        return;
    }
    tab->script_text = script_text;
    tab->script_modified_since_compile = false;
    tab->worker_crashed = false;
    tab->worker_crash_detail.clear();
    if (tab->scheduler) {
        tab->activity = engine::SchedulerActivity::Compiling;
        tab->busy_frame = -1;
        emit tabActivityChanged(tab->id, tab->activity, -1);
        const QByteArray utf8 = script_text.toUtf8();
        (void)tab->scheduler->compileScript(std::string(utf8.constData(), utf8.size()),
                                            tab->file_path, tab->current_frame);
    }
}

void TabManager::seekActive(int frame) {
    auto* tab = activeTab();
    if (tab != nullptr && tab->scheduler) {
        tab->current_frame = frame;
        (void)tab->scheduler->seek(frame);
    }
    // Synchronized seek for pinned Compare Tab B
    auto* cmp = compareTab();
    if (cmp != nullptr && cmp != tab && cmp->scheduler) {
        cmp->current_frame = frame;
        (void)cmp->scheduler->seek(frame);
    }
}

void TabManager::clearActiveCache() {
    if (auto* tab = activeTab(); tab != nullptr && tab->scheduler) {
        tab->scheduler->clearCache();
    }
}

void TabManager::clearAllCaches() {
    for (auto& t : tabs_) {
        if (t && t->scheduler) {
            t->scheduler->clearCache();
        }
    }
}

void TabManager::applyCacheSettings(int frame_cache_mb, int prefetch_ahead, int prefetch_behind) {
    cache_mb_ = std::clamp(frame_cache_mb, 64, 8192);
    sched_config_.prefetch_ahead = std::clamp(prefetch_ahead, 0, 64);
    sched_config_.prefetch_behind = std::clamp(prefetch_behind, 0, 16);
    const std::size_t bytes = static_cast<std::size_t>(cache_mb_) * 1024ULL * 1024ULL;
    for (auto& t : tabs_) {
        if (t && t->cache) {
            t->cache->setMaxBytes(bytes);
        }
        if (t && t->scheduler) {
            t->scheduler->setConfig(sched_config_);
        }
    }
}

void TabManager::setTabIsolationMode(int index, engine::PluginIsolationMode mode) {
    auto* tab = tabAt(index);
    if (tab == nullptr || tab->isolation_mode == mode) {
        return;
    }
    if (auto doomed = std::move(tab->scheduler)) {
        enqueueAsyncShutdown(std::move(doomed));
    }
    tab->isolation_mode = mode;
    tab->worker_crashed = false;
    tab->worker_crash_detail.clear();
    tab->last_error.reset();
    if (tab->cache) {
        tab->cache->clear();
    }
    attachScheduler(*tab);
    compileTab(index, tab->script_text);
}

void TabManager::respawnTabWorker(int index) {
    auto* tab = tabAt(index);
    if (tab == nullptr || tab->isolation_mode != engine::PluginIsolationMode::OutOfProcess) {
        return;
    }
    if (auto doomed = std::move(tab->scheduler)) {
        enqueueAsyncShutdown(std::move(doomed));
    }
    tab->worker_crashed = false;
    tab->worker_crash_detail.clear();
    tab->last_error.reset();
    if (tab->cache) {
        tab->cache->clear();
    }
    attachScheduler(*tab);
    compileTab(index, tab->script_text);
}

void TabManager::addAutoloadDir(std::filesystem::path dir) {
    if (dir.empty()) {
        return;
    }
    autoload_dirs_.push_back(std::move(dir));
    for (auto& t : tabs_) {
        if (t && t->scheduler) {
            t->scheduler->setAutoloadDirs(autoload_dirs_);
        }
    }
}

void TabManager::setAutoloadDirs(std::vector<std::filesystem::path> dirs) {
    autoload_dirs_ = std::move(dirs);
    for (auto& t : tabs_) {
        if (t && t->scheduler) {
            t->scheduler->setAutoloadDirs(autoload_dirs_);
        }
    }
}

ScriptTab* TabManager::findById(int tab_id) noexcept {
    for (auto& t : tabs_) {
        if (t && t->id == tab_id) {
            return t.get();
        }
    }
    return nullptr;
}

}  // namespace avsprism::ui
