#include "avs/AvsLibrary.h"
#include "engine/FrameScheduler.h"
#include "engine/OutOfProcessSession.h"
#include "engine/ThreadPool.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <objbase.h>
#endif

using namespace avsprism;
using namespace avsprism::engine;

namespace {

class StaAffinityMockBackend final : public ISessionBackend {
public:
    struct State {
        std::mutex m;
        std::condition_variable cv;
        bool compiled = false;
        std::thread::id compile_tid;
        std::thread::id reset_tid;
        bool reset_called = false;
        bool reset_had_com_sta = false;
        int reset_count = 0;
    };

    explicit StaAffinityMockBackend(std::shared_ptr<State> st) : state_(std::move(st)) {}

    void setAutoloadDirs(std::vector<std::filesystem::path>) override {}
    void setMemoryMaxMb(int) override {}

    std::expected<CompileOutcome, avs::ScriptError> compileScript(
        std::string_view, const std::filesystem::path&, std::uint64_t revision) override {
        {
            std::scoped_lock lock(state_->m);
            state_->compile_tid = std::this_thread::get_id();
            state_->compiled = true;
        }
        state_->cv.notify_all();

        CompileOutcome out;
        out.revision = revision;
        out.value_kind = avs::EvalValueKind::Clip;
        out.clip_info = avs::ClipInfo{
            .width = 64,
            .height = 64,
            .fps_num = 24,
            .fps_den = 1,
            .num_frames = 10,
            .format = avs::describePixelFormat(AVS_CS_BGR32),
            .has_video = true,
        };
        return out;
    }

    std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> decodeFrame(
        int frame_number, std::uint64_t revision) override {
        return avs::FrameBuffer::allocate(frame_number, 64, 64,
                                          avs::describePixelFormat(AVS_CS_BGR32), revision);
    }

    std::expected<void, avs::ScriptError> readAudio(void*, std::int64_t, std::int64_t) override {
        return {};
    }
    std::expected<std::string, avs::ScriptError> dumpFilterGraph(int) override { return ""; }
    std::optional<avs::ClipInfo> clipInfo() const override { return std::nullopt; }

    void reset() override {
        std::scoped_lock lock(state_->m);
        if (!state_->reset_called) {
            state_->reset_called = true;
            state_->reset_tid = std::this_thread::get_id();
#ifdef _WIN32
            const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (hr == S_FALSE) {
                state_->reset_had_com_sta = true;
                CoUninitialize();
            } else if (hr == S_OK) {
                state_->reset_had_com_sta = false;
                CoUninitialize();
            }
#else
            state_->reset_had_com_sta = true;
#endif
        }
        ++state_->reset_count;
    }

private:
    std::shared_ptr<State> state_;
};

class BlockingMockBackend final : public ISessionBackend {
public:
    struct Latch {
        std::mutex m;
        std::condition_variable cv;
        bool entered = false;
        bool release = false;
    };

    explicit BlockingMockBackend(std::shared_ptr<Latch> latch) : latch_(std::move(latch)) {}

    void setAutoloadDirs(std::vector<std::filesystem::path>) override {}
    void setMemoryMaxMb(int) override {}

    std::expected<CompileOutcome, avs::ScriptError> compileScript(
        std::string_view, const std::filesystem::path&, std::uint64_t revision) override {
        std::unique_lock lock(latch_->m);
        latch_->entered = true;
        latch_->cv.notify_all();
        latch_->cv.wait(lock, [this]() { return latch_->release; });
        CompileOutcome out;
        out.revision = revision;
        return out;
    }

    std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> decodeFrame(
        int, std::uint64_t) override {
        return std::unexpected(avs::ScriptError{.message = "unused"});
    }
    std::expected<void, avs::ScriptError> readAudio(void*, std::int64_t, std::int64_t) override {
        return {};
    }
    std::expected<std::string, avs::ScriptError> dumpFilterGraph(int) override { return ""; }
    std::optional<avs::ClipInfo> clipInfo() const override { return std::nullopt; }
    void reset() override {}

private:
    std::shared_ptr<Latch> latch_;
};

}  // namespace

TEST_CASE("FrameScheduler resets backend on creating STA worker thread before CoUninitialize",
          "[engine][shutdown]") {
    auto state = std::make_shared<StaAffinityMockBackend::State>();
    auto cache = std::make_shared<FrameCache>(16ULL * 1024ULL * 1024ULL);
    FrameScheduler sched(std::make_unique<StaAffinityMockBackend>(state), cache);

    (void)sched.compileScript("BlankClip()");
    {
        std::unique_lock lock(state->m);
        REQUIRE(state->cv.wait_for(lock, std::chrono::seconds(2), [&]() { return state->compiled; }));
    }

    REQUIRE(sched.waitForStop(std::chrono::seconds(2)));
    REQUIRE(cache->stats().used_bytes == 0);
    REQUIRE(state->reset_called);
    REQUIRE(state->reset_tid == state->compile_tid);
    REQUIRE(state->reset_tid != std::this_thread::get_id());
    REQUIRE(state->reset_had_com_sta);
}

TEST_CASE("FrameScheduler::waitForStop and ThreadPool::shutdownAndWait bound wedged tasks",
          "[engine][shutdown]") {
    // 1. FrameScheduler bounded wait returns false promptly when backend is wedged
    auto latch = std::make_shared<BlockingMockBackend::Latch>();
    auto cache = std::make_shared<FrameCache>(8ULL * 1024ULL * 1024ULL);
    {
        FrameScheduler sched(std::make_unique<BlockingMockBackend>(latch), cache);
        (void)sched.compileScript("SlowFilter()");
        {
            std::unique_lock lock(latch->m);
            REQUIRE(latch->cv.wait_for(lock, std::chrono::seconds(2),
                                       [&]() { return latch->entered; }));
        }

        const auto t0 = std::chrono::steady_clock::now();
        REQUIRE_FALSE(sched.waitForStop(std::chrono::milliseconds(60)));
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0);
        REQUIRE(elapsed.count() < 500);

        {
            std::scoped_lock lock(latch->m);
            latch->release = true;
        }
        latch->cv.notify_all();
        REQUIRE(sched.waitForStop(std::chrono::seconds(2)));
    }

    // 2. ThreadPool bounded shutdownAndWait returns false when a task ignores stop_token
    {
        std::mutex pm;
        std::condition_variable pcv;
        bool task_started = false;
        bool release_task = false;
        ThreadPool pool(1);
        pool.submit(TaskPriority::Normal, [&](std::stop_token) {
            std::unique_lock lock(pm);
            task_started = true;
            pcv.notify_all();
            pcv.wait(lock, [&]() { return release_task; });
        });
        {
            std::unique_lock lock(pm);
            REQUIRE(pcv.wait_for(lock, std::chrono::seconds(2), [&]() { return task_started; }));
        }

        const auto t0 = std::chrono::steady_clock::now();
        REQUIRE_FALSE(pool.shutdownAndWait(std::chrono::milliseconds(60)));
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0);
        REQUIRE(elapsed.count() < 500);

        {
            std::scoped_lock lock(pm);
            release_task = true;
        }
        pcv.notify_all();
        REQUIRE(pool.shutdownAndWait(std::chrono::seconds(2)));
    }
}

#ifdef _WIN32
TEST_CASE("OutOfProcessSession::requestAbort unblocks busy worker pipe without auto-respawn",
          "[engine][shutdown][worker]") {
    if (!avs::AvsLibrary::load().has_value()) {
        SKIP("AviSynth.dll not available");
    }

    std::atomic<int> crash_events{0};
    OutOfProcessSessionConfig cfg;
    cfg.worker_exe_path = AVSPRISM_WORKER_EXE_PATH;
    cfg.auto_respawn = true;
    cfg.on_worker_crashed = [&](const WorkerCrashEvent&) { crash_events.fetch_add(1); };

    auto backend = std::make_unique<OutOfProcessSession>(std::move(cfg));
    auto* raw_backend = backend.get();
    auto cache = std::make_shared<FrameCache>(16ULL * 1024ULL * 1024ULL);
    FrameScheduler sched(std::move(backend), cache);

    // Warm up the worker with a fast clip first so pipe & process are live
    std::mutex m;
    std::condition_variable cv;
    bool warmed = false;
    sched.setCallbacks({
        .on_compiled = [&](std::uint64_t, std::expected<CompileOutcome, avs::ScriptError>) {
            {
                std::scoped_lock lock(m);
                warmed = true;
            }
            cv.notify_all();
        },
    });
    (void)sched.compileScript("BlankClip(length=5, width=64, height=64)");
    {
        std::unique_lock lock(m);
        REQUIRE(cv.wait_for(lock, std::chrono::seconds(10), [&]() { return warmed; }));
    }
    REQUIRE(raw_backend->isWorkerAlive());

    // Now start a multi-second recursive AviSynth evaluation inside the isolated worker
    (void)sched.compileScript(
        "function SlowSpin(int n) { return n <= 0 ? 0 : SlowSpin(n - 1) + SlowSpin(n - 1) }\n"
        "SlowSpin(24)\n"
        "BlankClip(length=5, width=64, height=64)\n");
    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    const auto t0 = std::chrono::steady_clock::now();
    REQUIRE(sched.waitForStop(std::chrono::milliseconds(1500)));
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0);
    REQUIRE(elapsed.count() < 1500);
    REQUIRE(crash_events.load() == 0);
    REQUIRE_FALSE(raw_backend->isWorkerAlive());
}
#endif
