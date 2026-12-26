#pragma once

#include "avs/AvsLibrary.h"
#include "engine/AppSettings.h"
#include "engine/FrameCache.h"
#include "engine/FrameScheduler.h"
#include "engine/OutOfProcessSession.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

namespace avsprism::ui {

struct ScriptTab {
    int id = 0;
    QString title;
    std::filesystem::path file_path;
    QString script_text;
    bool dirty = false;
    bool script_modified_since_compile = false;
    std::optional<QString> pending_external_script;
    bool pending_external_conflict = false;
    std::vector<std::filesystem::path> imported_files;
    engine::PluginIsolationMode isolation_mode = engine::PluginIsolationMode::InProcess;
    std::uint32_t worker_crash_count = 0;
    bool worker_crashed = false;
    bool worker_auto_respawned = false;
    QString worker_crash_detail;
    int current_frame = 0;
    engine::SchedulerActivity activity = engine::SchedulerActivity::Idle;
    int busy_frame = -1;

    std::shared_ptr<engine::FrameCache> cache;
    std::shared_ptr<engine::FrameScheduler> scheduler;
    std::optional<avs::ClipInfo> clip_info;
    std::shared_ptr<const avs::FrameBuffer> last_frame;
    std::optional<avs::ScriptError> last_error;
};

class TabManager final : public QObject {
    Q_OBJECT

public:
    explicit TabManager(std::shared_ptr<avs::AvsLibrary> library, QObject* parent = nullptr);
    ~TabManager() override;

    int createTab(const QString& title, const QString& initial_script,
                  const std::filesystem::path& file_path = {});
    void closeTab(int index);

    [[nodiscard]] int count() const noexcept { return static_cast<int>(tabs_.size()); }
    [[nodiscard]] int activeIndex() const noexcept { return active_index_; }
    [[nodiscard]] int compareIndex() const noexcept { return compare_index_; }

    void setActiveIndex(int index);
    void setCompareIndex(int index);

    [[nodiscard]] ScriptTab* tabAt(int index) noexcept;
    [[nodiscard]] ScriptTab* activeTab() noexcept;
    [[nodiscard]] ScriptTab* compareTab() noexcept;

    void compileTab(int index, const QString& script_text);
    void seekActive(int frame);
    void clearActiveCache();
    void clearAllCaches();
    void beginShutdownAll();
    [[nodiscard]] bool shutdownForProcessExit(std::chrono::milliseconds timeout);
    void applyCacheSettings(int frame_cache_mb, int prefetch_ahead, int prefetch_behind);
    void setDefaultIsolationMode(engine::PluginIsolationMode mode) noexcept {
        default_isolation_ = mode;
    }
    void setAutoRespawnWorker(bool enabled) noexcept { auto_respawn_worker_ = enabled; }
    void setAvsDllPath(std::filesystem::path path) { avs_dll_path_ = std::move(path); }
    void setTabIsolationMode(int index, engine::PluginIsolationMode mode);
    void respawnTabWorker(int index);
    void addAutoloadDir(std::filesystem::path dir);
    void setAutoloadDirs(std::vector<std::filesystem::path> dirs);
    [[nodiscard]] const std::vector<std::filesystem::path>& autoloadDirs() const noexcept {
        return autoload_dirs_;
    }

signals:
    void tabCompiled(int tab_id, const avsprism::engine::CompileOutcome& outcome);
    void tabCompileFailed(int tab_id, const avsprism::avs::ScriptError& error);
    void tabFrameReady(int tab_id, const avsprism::engine::FrameDelivery& delivery);
    void tabFrameError(int tab_id, int frame, const avsprism::avs::ScriptError& error);
    void tabCacheUpdated(int tab_id);
    void tabActivityChanged(int tab_id, avsprism::engine::SchedulerActivity activity, int frame);
    void tabWorkerCrashed(int tab_id, const avsprism::engine::WorkerCrashEvent& ev);

private:
    struct ClosingWorker {
        std::shared_ptr<std::atomic<bool>> finished;
        std::jthread thread;
    };

    void attachScheduler(ScriptTab& tab);
    void pruneFinishedClosingWorkers();
    void enqueueAsyncShutdown(std::shared_ptr<engine::FrameScheduler> sched);
    [[nodiscard]] ScriptTab* findById(int tab_id) noexcept;

    std::shared_ptr<avs::AvsLibrary> library_;
    std::filesystem::path avs_dll_path_;
    engine::PluginIsolationMode default_isolation_ = engine::PluginIsolationMode::InProcess;
    bool auto_respawn_worker_ = true;
    std::vector<std::filesystem::path> autoload_dirs_;
    int cache_mb_ = 512;
    engine::FrameSchedulerConfig sched_config_{};
    std::vector<std::unique_ptr<ScriptTab>> tabs_;
    std::vector<ClosingWorker> closing_workers_;
    int next_tab_id_ = 1;
    int active_index_ = -1;
    int compare_index_ = -1;
};

}  // namespace avsprism::ui
