#include "engine/ScriptFileWatcher.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

struct TempDir {
    std::filesystem::path root;

    TempDir() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = std::filesystem::temp_directory_path() /
               ("avsprism_watcher_test_" + std::to_string(stamp));
        std::filesystem::create_directories(root);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }

    std::filesystem::path writeText(const std::filesystem::path& rel, std::string_view text) const {
        const auto full = root / rel;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream out(full, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        return full;
    }
};

struct EventCollector {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<avsprism::engine::FileChangeEvent> events;

    void push(avsprism::engine::FileChangeEvent ev) {
        {
            std::scoped_lock lock(mutex);
            events.push_back(std::move(ev));
        }
        cv.notify_all();
    }

    bool waitForCount(std::size_t target, std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, timeout, [&]() { return events.size() >= target; });
    }

    std::size_t count() {
        std::scoped_lock lock(mutex);
        return events.size();
    }

    avsprism::engine::FileChangeEvent last() {
        std::scoped_lock lock(mutex);
        return events.back();
    }
};

}  // namespace

TEST_CASE("ScriptFileWatcher detects direct overwrites, atomic replaces, and suppresses no-ops",
          "[engine][watcher]") {
    using namespace avsprism::engine;
    TempDir tmp;
    const auto script = tmp.writeText("clip.avs", "BlankClip(width=320, height=240)\n");

    EventCollector collector;
    ScriptFileWatcherConfig cfg;
    cfg.settle_delay = std::chrono::milliseconds(30);
    cfg.retry_delay = std::chrono::milliseconds(25);

    ScriptFileWatcher watcher(cfg, [&](FileChangeEvent ev) { collector.push(std::move(ev)); });
    watcher.recordDiskContent(script, "BlankClip(width=320, height=240)\n");
    watcher.setWatchedPaths({script});
    // Allow worker thread to arm ReadDirectoryChangesW on temp dir
    std::this_thread::sleep_for(std::chrono::milliseconds(60));

    // 1. Direct overwrite
    (void)tmp.writeText("clip.avs", "BlankClip(width=640, height=360)\n");
    REQUIRE(collector.waitForCount(1, std::chrono::milliseconds(2000)));
    REQUIRE(collector.last().content_utf8 == "BlankClip(width=640, height=360)\n");

    // 2. Identical content rewrite emits zero additional events
    (void)tmp.writeText("clip.avs", "BlankClip(width=640, height=360)\n");
    std::this_thread::sleep_for(std::chrono::milliseconds(160));
    REQUIRE(collector.count() == 1);

    // 3. Self-save via recordDiskContent suppresses reload
    const std::string self_saved = "BlankClip(width=720, height=404)\n";
    watcher.recordDiskContent(script, self_saved);
    (void)tmp.writeText("clip.avs", self_saved);
    std::this_thread::sleep_for(std::chrono::milliseconds(160));
    REQUIRE(collector.count() == 1);

#ifdef _WIN32
    // 4. Multiple consecutive atomic temp-file replacements (MoveFileExW MOVEFILE_REPLACE_EXISTING)
    for (int step = 0; step < 2; ++step) {
        const std::string body =
            "BlankClip(width=" + std::to_string(800 + step * 16) + ", height=450)\n";
        const auto stage = tmp.writeText("clip.avs.tmp", body);
        REQUIRE(MoveFileExW(stage.c_str(), script.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE);
        REQUIRE(collector.waitForCount(static_cast<std::size_t>(2 + step),
                                       std::chrono::milliseconds(2000)));
        REQUIRE(collector.last().content_utf8 == body);
    }

    // 5. Exclusive write lock held transiently retries cleanly and delivers complete bytes
    const std::string locked_body = "BlankClip(width=1280, height=720)\n";
    {
        HANDLE h = CreateFileW(script.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        REQUIRE(h != INVALID_HANDLE_VALUE);
        std::this_thread::sleep_for(std::chrono::milliseconds(70));
        DWORD written = 0;
        REQUIRE(WriteFile(h, locked_body.data(), static_cast<DWORD>(locked_body.size()), &written,
                          nullptr) != FALSE);
        CloseHandle(h);
    }
    REQUIRE(collector.waitForCount(4, std::chrono::milliseconds(2000)));
    REQUIRE(collector.last().content_utf8 == locked_body);
#endif

    // 6. Stop joins cleanly and rapidly
    const auto t0 = std::chrono::steady_clock::now();
    watcher.stop();
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0);
    REQUIRE(elapsed.count() < 500);
}
