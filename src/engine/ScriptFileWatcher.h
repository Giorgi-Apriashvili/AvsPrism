#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace avsprism::engine {

struct ScriptFileWatcherConfig {
    std::chrono::milliseconds settle_delay{45};
    std::chrono::milliseconds retry_delay{35};
    int max_retries = 6;
};

struct FileChangeEvent {
    std::filesystem::path path;
    std::string content_utf8;
};

class ScriptFileWatcher final {
public:
    using Callback = std::function<void(FileChangeEvent)>;

    explicit ScriptFileWatcher(ScriptFileWatcherConfig config = {}, Callback callback = {});
    ~ScriptFileWatcher();

    ScriptFileWatcher(const ScriptFileWatcher&) = delete;
    ScriptFileWatcher& operator=(const ScriptFileWatcher&) = delete;
    ScriptFileWatcher(ScriptFileWatcher&&) = delete;
    ScriptFileWatcher& operator=(ScriptFileWatcher&&) = delete;

    void setCallback(Callback callback);
    void setWatchedPaths(const std::vector<std::filesystem::path>& paths);
    void recordDiskContent(const std::filesystem::path& path, std::string content_utf8);
    void requestRescan() noexcept;
    void stop() noexcept;

    [[nodiscard]] static std::string normalizePathKey(const std::filesystem::path& path);
    [[nodiscard]] static std::optional<std::string> readFileBytesShared(
        const std::filesystem::path& path) noexcept;

private:
    void wakeWorker() noexcept;
    void workerLoop();

    ScriptFileWatcherConfig config_;

    std::mutex mutex_;
    Callback callback_;
    std::vector<std::filesystem::path> desired_paths_;
    bool paths_dirty_ = false;
    bool rescan_requested_ = false;
    bool stopping_ = false;
    std::unordered_map<std::string, std::string> pending_records_;

    void* wake_event_ = nullptr;
    std::jthread worker_;
};

}  // namespace avsprism::engine
