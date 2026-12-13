#include "engine/FrameScheduler.h"
#include "engine/InProcessSession.h"

#include <avisynth_c_loader.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <format>
#include <mutex>
#include <thread>
#include <vector>

using namespace avsprism::avs;
using namespace avsprism::engine;

namespace {

class SlowMockBackend final : public ISessionBackend {
public:
    explicit SlowMockBackend(std::chrono::milliseconds decode_delay) : delay_(decode_delay) {}

    void setAutoloadDirs(std::vector<std::filesystem::path>) override {}
    void setMemoryMaxMb(int) override {}

    std::expected<CompileOutcome, ScriptError> compileScript(std::string_view,
                                                             const std::filesystem::path&,
                                                             std::uint64_t revision) override {
        info_.width = 32;
        info_.height = 32;
        info_.fps_num = 24;
        info_.fps_den = 1;
        info_.num_frames = 300;
        info_.has_video = true;
        info_.format = describePixelFormat(AVS_CS_YV12);
        return CompileOutcome{
            .revision = revision,
            .value_kind = EvalValueKind::Clip,
            .clip_info = info_,
            .display_value = "<clip>",
            .compile_ms = 0.5,
        };
    }

    std::expected<std::shared_ptr<FrameBuffer>, ScriptError> decodeFrame(
        int frame_number, std::uint64_t revision) override {
        std::this_thread::sleep_for(delay_);
        auto fb = FrameBuffer::allocate(frame_number, 32, 32, info_.format, revision);
        fb->mutablePlaneRow(0, 0)[0] = static_cast<std::uint8_t>(frame_number & 0xFF);
        return fb;
    }

    std::expected<void, ScriptError> readAudio(void*, std::int64_t, std::int64_t) override {
        return {};
    }
    std::expected<std::string, ScriptError> dumpFilterGraph(int) override { return ""; }
    std::optional<ClipInfo> clipInfo() const override { return info_; }
    void reset() override {}

private:
    std::chrono::milliseconds delay_;
    ClipInfo info_;
};

}  // namespace

TEST_CASE("FrameScheduler coalesces rapid scrub storms (latest-wins)", "[engine][scheduler]") {
    auto cache = std::make_shared<FrameCache>(16ULL * 1024ULL * 1024ULL);
    auto backend = std::make_unique<SlowMockBackend>(std::chrono::milliseconds(10));
    FrameScheduler scheduler(std::move(backend), cache,
                             FrameSchedulerConfig{.prefetch_ahead = 0, .prefetch_behind = 0});

    std::mutex mtx;
    std::condition_variable cv;
    bool compiled = false;
    int last_frame = -1;

    scheduler.setCallbacks({
        .on_compiled =
            [&](std::uint64_t, std::expected<CompileOutcome, ScriptError> res) {
                std::scoped_lock lk(mtx);
                compiled = res.has_value();
                cv.notify_all();
            },
        .on_frame_ready =
            [&](FrameDelivery d) {
                std::scoped_lock lk(mtx);
                last_frame = d.frame_number;
                cv.notify_all();
            },
    });

    (void)scheduler.compileScript("mock", {}, 0);
    {
        std::unique_lock lk(mtx);
        REQUIRE(cv.wait_for(lk, std::chrono::seconds(5), [&]() { return compiled; }));
    }

    const auto t0 = std::chrono::steady_clock::now();
    for (int f = 1; f <= 200; ++f) {
        (void)scheduler.seek(f);
    }

    {
        std::unique_lock lk(mtx);
        REQUIRE(cv.wait_for(lk, std::chrono::seconds(5), [&]() { return last_frame == 200; }));
    }
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
            .count();

    const auto tel = scheduler.telemetry();
    REQUIRE(tel.coalesced_seeks >= 150);
    REQUIRE(elapsed_ms < 500);
}

TEST_CASE("FrameScheduler prefetches ahead and delivers instant cache hits", "[engine][scheduler]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());

    auto cache = std::make_shared<FrameCache>(32ULL * 1024ULL * 1024ULL);
    FrameScheduler scheduler(std::make_unique<InProcessSession>(*lib), cache,
                             FrameSchedulerConfig{.prefetch_ahead = 6, .prefetch_behind = 2});

    std::mutex mtx;
    std::condition_variable cv;
    std::optional<FrameDelivery> latest;

    scheduler.setCallbacks({
        .on_frame_ready =
            [&](FrameDelivery d) {
                std::scoped_lock lk(mtx);
                latest = std::move(d);
                cv.notify_all();
            },
    });

    const auto rev = scheduler.compileScript(
        "BlankClip(length=60, width=64, height=32, pixel_type=\"YV12\", color_yuv=$428080)",
        "prefetch.avs", 20);

    {
        std::unique_lock lk(mtx);
        REQUIRE(cv.wait_for(lk, std::chrono::seconds(5),
                            [&]() { return latest.has_value() && latest->frame_number == 20; }));
    }

    // Wait briefly for directional lookahead prefetch to cache frame 22
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!cache->contains(rev, 22) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(cache->contains(rev, 22));

    // Seeking to prefetched frame 22 hits RAM synchronously with 0ms decode
    (void)scheduler.seek(22);
    {
        std::unique_lock lk(mtx);
        REQUIRE(latest.has_value());
        REQUIRE(latest->frame_number == 22);
        REQUIRE(latest->from_cache);
        REQUIRE(latest->decode_ms == 0.0);
    }
}

TEST_CASE("4 concurrent tab FrameSchedulers run C++ plugins + Prefetch(2) safely under stress",
          "[engine][scheduler][stress]") {
    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());

    constexpr int kTabs = 4;
    std::vector<std::unique_ptr<FrameScheduler>> tabs;
    std::atomic<int> stale_deliveries{0};
    std::atomic<int> wrong_pixels{0};
    std::atomic<int> completed_tabs{0};

    std::mutex mtx;
    std::condition_variable cv;

    for (int t = 0; t < kTabs; ++t) {
        const int delta = (t + 1) * 10;
        const int expected_y = 0x30 + delta;

        auto cache = std::make_shared<FrameCache>(4ULL * 1024ULL * 1024ULL);
        auto sched = std::make_unique<FrameScheduler>(
            std::make_unique<InProcessSession>(*lib), cache,
            FrameSchedulerConfig{.prefetch_ahead = 4, .prefetch_behind = 1});

        auto* raw_sched = sched.get();
        sched->setCallbacks({
            .on_frame_ready =
                [raw_sched, expected_y, &stale_deliveries, &wrong_pixels, &completed_tabs, &mtx,
                 &cv](FrameDelivery d) {
                    if (d.revision != raw_sched->activeRevision()) {
                        ++stale_deliveries;
                        return;
                    }
                    const auto px = d.frame->samplePixel(8, 8);
                    if (!px.valid || static_cast<int>(px.int_values[0]) != expected_y) {
                        ++wrong_pixels;
                    }
                    if (d.frame_number == 35) {
                        std::scoped_lock lk(mtx);
                        ++completed_tabs;
                        cv.notify_all();
                    }
                },
        });

        const std::string script = std::format(
            "LoadPlugin(\"{}\")\n"
            "BlankClip(length=40, width=64, height=32, pixel_type=\"YV12\", color_yuv=$308080)\n"
            "PrismCppGain(delta={}, write_props=true)\n"
            "Prefetch(2)\n",
            AVSPRISM_TEST_CPP_PLUGIN_PATH, delta);

        (void)sched->compileScript(script, std::format("tab{}.avs", t), 0);
        tabs.push_back(std::move(sched));
    }

    // Hammer concurrent seeks across all 4 tabs, ending on frame 35
    for (int step = 0; step < 30; ++step) {
        for (int t = 0; t < kTabs; ++t) {
            (void)tabs[static_cast<std::size_t>(t)]->seek((step * 7 + t * 3) % 35);
        }
    }
    for (int t = 0; t < kTabs; ++t) {
        (void)tabs[static_cast<std::size_t>(t)]->seek(35);
    }

    {
        std::unique_lock lk(mtx);
        REQUIRE(cv.wait_for(lk, std::chrono::seconds(10),
                            [&]() { return completed_tabs.load() >= kTabs; }));
    }

    for (auto& tab : tabs) {
        const auto tel = tab->telemetry();
        REQUIRE(tel.cache_stats.used_bytes <= tel.cache_stats.max_bytes);
        tab->shutdown();
    }

    REQUIRE(stale_deliveries.load() == 0);
    REQUIRE(wrong_pixels.load() == 0);
}
