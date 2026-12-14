#include "avs/AvsLibrary.h"
#include "engine/FrameScheduler.h"
#include "engine/InProcessSession.h"
#include "engine/OutOfProcessSession.h"
#include "engine/WorkerIpc.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <format>
#include <mutex>
#include <string>
#include <vector>

using namespace avsprism::avs;
using namespace avsprism::engine;

namespace {

std::filesystem::path workerExePath() {
#ifdef AVSPRISM_WORKER_EXE_PATH
    return std::filesystem::path(AVSPRISM_WORKER_EXE_PATH);
#else
    return OutOfProcessSession::defaultWorkerExecutablePath();
#endif
}

std::string escapedAvsPath(const char* raw_path) {
    std::string out(raw_path);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

}  // namespace

TEST_CASE("WorkerIpc binary codecs round-trip CompileOutcome, ClipInfo, FunctionSignature, and FrameProperties",
          "[engine][ipc][worker]") {
    CompileOutcome orig;
    orig.revision = 42;
    orig.value_kind = EvalValueKind::Clip;
    orig.display_value = "<clip>";
    orig.compile_ms = 17.75;
    ClipInfo ci;
    ci.width = 1920;
    ci.height = 1080;
    ci.fps_num = 24000;
    ci.fps_den = 1001;
    ci.num_frames = 500;
    ci.format = describePixelFormat(AVS_CS_YUV420P10);
    ci.has_video = true;
    ci.has_audio = true;
    ci.audio_sample_rate = 48000;
    ci.audio_channels = 2;
    ci.audio_sample_type = 16;  // AVS_SAMPLE_FLOAT
    ci.num_audio_samples = 960000;
    orig.clip_info = ci;

    FunctionSignature sig;
    sig.name = "PrismCustomFilter";
    sig.raw_params = "c[strength]f[mode]s";
    sig.source = FunctionSource::Plugin;
    sig.origin_file = "custom.dll";
    sig.params = parseAvsParamString(sig.raw_params);
    orig.discovered_plugins.push_back(sig);

    ipc::BinaryWriter w;
    ipc::writeCompileOutcome(w, orig);
    ipc::BinaryReader r(w.data());
    CompileOutcome decoded;
    REQUIRE(ipc::readCompileOutcome(r, decoded));
    REQUIRE(r.remaining() == 0);
    REQUIRE(decoded.revision == 42);
    REQUIRE(decoded.clip_info.has_value());
    REQUIRE(decoded.clip_info->width == 1920);
    REQUIRE(decoded.clip_info->height == 1080);
    REQUIRE(decoded.clip_info->format.bits_per_component == 10);
    REQUIRE(decoded.clip_info->audio_sample_rate == 48000);
    REQUIRE(decoded.discovered_plugins.size() == 1);
    REQUIRE(decoded.discovered_plugins[0].name == "PrismCustomFilter");
    REQUIRE(decoded.discovered_plugins[0].params.size() == 3);

    // FrameProperties round-trip across Int, Float, Utf8String, and Binary types
    FrameProperties props;
    props.set("_Matrix", FramePropertyValue{.kind = FramePropertyValue::Kind::Int,
                                            .ints = {1},
                                            .element_count = 1});
    props.set("Gain", FramePropertyValue{.kind = FramePropertyValue::Kind::Float,
                                         .floats = {1.25, 2.5},
                                         .element_count = 2});
    props.set("_PictType", FramePropertyValue{.kind = FramePropertyValue::Kind::Utf8String,
                                              .strings = {"I"},
                                              .element_count = 1});
    props.set("Blob", FramePropertyValue{.kind = FramePropertyValue::Kind::Binary,
                                         .binaries = {{0xDE, 0xAD, 0xBE, 0xEF}},
                                         .element_count = 1});

    ipc::DecodeFrameMeta meta;
    meta.frame_number = 7;
    meta.revision = 42;
    meta.width = 640;
    meta.height = 360;
    meta.pixel_type = AVS_CS_YUV420P10;
    meta.shm_epoch = 2;
    meta.slot_index = 3;
    meta.shm_slot_bytes = 16ULL * 1024ULL * 1024ULL;
    meta.storage_bytes = 691200;
    meta.properties = props;

    ipc::BinaryWriter mw;
    ipc::writeDecodeFrameMeta(mw, meta);
    ipc::BinaryReader mr(mw.data());
    ipc::DecodeFrameMeta dec_meta;
    REQUIRE(ipc::readDecodeFrameMeta(mr, dec_meta));
    REQUIRE(dec_meta.frame_number == 7);
    REQUIRE(dec_meta.shm_epoch == 2);
    REQUIRE(dec_meta.slot_index == 3);
    REQUIRE(dec_meta.shm_slot_bytes == 16ULL * 1024ULL * 1024ULL);
    REQUIRE(dec_meta.properties.matrix() == 1);
    REQUIRE(dec_meta.properties.getFloat("Gain", 1).value_or(0.0) == Catch::Approx(2.5));
    REQUIRE(dec_meta.properties.pictType() == "I");
    const auto* blob = dec_meta.properties.find("Blob");
    REQUIRE(blob != nullptr);
    REQUIRE(blob->binaries.size() == 1);
    REQUIRE(blob->binaries[0] == std::vector<std::uint8_t>{0xDE, 0xAD, 0xBE, 0xEF});

    // Truncated payload must cleanly fail without crashing
    ipc::BinaryReader truncated(std::span<const std::uint8_t>(mw.data().data(), 12));
    ipc::DecodeFrameMeta bad_meta;
    REQUIRE_FALSE(ipc::readDecodeFrameMeta(truncated, bad_meta));
}

TEST_CASE("OutOfProcessSession decodes multi-format frames, plugins, properties, audio, and filter graph over shared memory",
          "[engine][worker][integration]") {
    OutOfProcessSessionConfig cfg;
    cfg.worker_exe_path = workerExePath();
    OutOfProcessSession session(cfg);

    // 1. Load C++ test plugin inside worker: verify pixel gain, all 4 frame property types, and plugin discovery
    const std::string plugin_path = escapedAvsPath(AVSPRISM_TEST_CPP_PLUGIN_PATH);
    const std::string plugin_script = std::format(
        "LoadPlugin(\"{}\")\n"
        "BlankClip(length=10, width=160, height=120, pixel_type=\"YV12\", color=$404040)\n"
        "PrismCppGain(delta=20, write_props=true)\n",
        plugin_path);

    auto compiled = session.compileScript(plugin_script, {}, 1);
    REQUIRE(compiled.has_value());
    REQUIRE(session.isWorkerAlive());
    REQUIRE(session.workerPid() != 0);
    REQUIRE(compiled->clip_info.has_value());
    REQUIRE(compiled->clip_info->width == 160);
    REQUIRE(compiled->clip_info->height == 120);
    const bool found_gain = std::any_of(
        compiled->discovered_plugins.begin(), compiled->discovered_plugins.end(),
        [](const FunctionSignature& s) { return s.name == "PrismCppGain"; });
    REQUIRE(found_gain);

    auto f3 = session.decodeFrame(3, 1);
    REQUIRE(f3.has_value());
    REQUIRE((*f3)->width == 160);
    REQUIRE((*f3)->height == 120);
    REQUIRE((*f3)->properties.getInt("PrismCppFrame") == 3);
    REQUIRE((*f3)->properties.getFloat("PrismCppDelta").value_or(0.0) == Catch::Approx(20.25));
    REQUIRE((*f3)->properties.getString("PrismCppTag") == "cpp_v14_ok");
    const auto* blob = (*f3)->properties.find("PrismCppBlob");
    REQUIRE(blob != nullptr);
    REQUIRE(blob->binaries.size() == 1);
    REQUIRE(blob->binaries[0] == std::vector<std::uint8_t>{0xDE, 0xAD, 0xBE, 0xEF});

    // 2. Large 1080p 16-bit RGB64 frame (16.58 MB > initial 4 MiB slot) triggers dynamic ring growth!
    auto big_comp = session.compileScript(
        "BlankClip(length=4, width=1920, height=1080, pixel_type=\"RGB64\", color=$204060)\n", {},
        2);
    REQUIRE(big_comp.has_value());
    REQUIRE(big_comp->clip_info->format.bits_per_component == 16);
    auto big_frame = session.decodeFrame(0, 2);
    REQUIRE(big_frame.has_value());
    REQUIRE((*big_frame)->width == 1920);
    REQUIRE((*big_frame)->height == 1080);
    REQUIRE((*big_frame)->storage.size() >= 1920ULL * 1080ULL * 8ULL);

    // 3. Audio read over shared memory matches InProcessSession bit-for-bit
    const std::string audio_script =
        "AudioDub(BlankClip(length=24, width=64, height=32, pixel_type=\"YV12\"), "
        "Tone(length=2.0, frequency=440.0, samplerate=48000, channels=2, level=0.5))\n";
    REQUIRE(session.compileScript(audio_script, {}, 3).has_value());
    std::vector<float> oop_audio(2048 * 2, 0.0f);
    REQUIRE(session.readAudio(oop_audio.data(), 0, 2048).has_value());

    auto lib = AvsLibrary::load();
    REQUIRE(lib.has_value());
    InProcessSession inproc(*lib);
    REQUIRE(inproc.compileScript(audio_script, {}, 1).has_value());
    std::vector<float> inproc_audio(2048 * 2, 0.0f);
    REQUIRE(inproc.readAudio(inproc_audio.data(), 0, 2048).has_value());
    REQUIRE(oop_audio == inproc_audio);

    // 4. DumpFilterGraph works across Named Pipe RPC when SetGraphAnalysis(true) is enabled
    REQUIRE(session
                .compileScript("SetGraphAnalysis(true)\n"
                               "BlankClip(length=10, width=160, height=120, pixel_type=\"YV12\")\n"
                               "Invert()\n",
                               {}, 4)
                .has_value());
    auto graph = session.dumpFilterGraph(0);
    REQUIRE(graph.has_value());
    REQUIRE(graph->find("avsprism_filter_graph.dot") != std::string::npos);
}

TEST_CASE("OutOfProcessSession contains uncatchable fatal plugin crash and auto-respawns worker",
          "[engine][worker][crash]") {
    std::mutex m;
    std::vector<WorkerCrashEvent> crashes;

    OutOfProcessSessionConfig cfg;
    cfg.worker_exe_path = workerExePath();
    cfg.auto_respawn = true;
    cfg.on_worker_crashed = [&](const WorkerCrashEvent& ev) {
        std::scoped_lock lock(m);
        crashes.push_back(ev);
    };

    OutOfProcessSession session(cfg);
    const std::string plugin_path = escapedAvsPath(AVSPRISM_TEST_CPP_PLUGIN_PATH);
    const std::string crash_script = std::format(
        "LoadPlugin(\"{}\")\n"
        "BlankClip(length=20, width=128, height=64, pixel_type=\"YV12\")\n"
        "PrismCppHardCrash(crash_frame=3)\n",
        plugin_path);

    REQUIRE(session.compileScript(crash_script, {}, 1).has_value());
    const std::uint32_t original_pid = session.workerPid();
    REQUIRE(original_pid != 0);

    // Frames 0..2 decode cleanly on original worker
    REQUIRE(session.decodeFrame(0, 1).has_value());
    REQUIRE(session.decodeFrame(2, 1).has_value());

    // Frame 3 triggers TerminateProcess(0xC0000409) inside AvsPrismWorker.exe!
    auto crashed_res = session.decodeFrame(3, 1);
    REQUIRE_FALSE(crashed_res.has_value());
    REQUIRE(crashed_res.error().message.find("0xC0000409") != std::string::npos);

    // Host survived unscathed, crash event was recorded, and fresh worker auto-respawned!
    {
        std::scoped_lock lock(m);
        REQUIRE(crashes.size() == 1);
        REQUIRE(crashes[0].exit_code == 0xC0000409u);
        REQUIRE(crashes[0].worker_pid == original_pid);
        REQUIRE(crashes[0].crash_count == 1);
        REQUIRE(crashes[0].auto_respawned == true);
    }
    REQUIRE(session.crashCount() == 1);
    REQUIRE(session.isWorkerAlive());
    REQUIRE(session.workerPid() != 0);
    REQUIRE(session.workerPid() != original_pid);

    // Recompiling a clean script immediately succeeds on the respawned worker
    REQUIRE(session
                .compileScript("BlankClip(length=10, width=320, height=180, pixel_type=\"YV12\")\n",
                               {}, 2)
                .has_value());
    auto recovered = session.decodeFrame(0, 2);
    REQUIRE(recovered.has_value());
    REQUIRE((*recovered)->width == 320);

    // Also verify auto_respawn=false + manual respawnWorker() recovery path
    session.setAutoRespawn(false);
    REQUIRE(session.compileScript(crash_script, {}, 3).has_value());
    const std::uint32_t second_pid = session.workerPid();
    REQUIRE_FALSE(session.decodeFrame(3, 3).has_value());
    REQUIRE_FALSE(session.isWorkerAlive());
    {
        std::scoped_lock lock(m);
        REQUIRE(crashes.size() == 2);
        REQUIRE(crashes[1].auto_respawned == false);
    }
    REQUIRE(session.respawnWorker().has_value());
    REQUIRE(session.isWorkerAlive());
    REQUIRE(session.workerPid() != second_pid);
    REQUIRE(session
                .compileScript("BlankClip(length=5, width=160, height=90, pixel_type=\"YV12\")\n",
                               {}, 4)
                .has_value());
    REQUIRE(session.decodeFrame(0, 4).has_value());
}

TEST_CASE("FrameScheduler runs smoothly over OutOfProcessSession with prefetch and cache hits",
          "[engine][worker][scheduler]") {
    OutOfProcessSessionConfig cfg;
    cfg.worker_exe_path = workerExePath();
    auto backend = std::make_unique<OutOfProcessSession>(cfg);
    auto cache = std::make_shared<FrameCache>(64ULL * 1024ULL * 1024ULL);
    FrameScheduler sched(std::move(backend), cache,
                         FrameSchedulerConfig{.prefetch_ahead = 4, .prefetch_behind = 1});

    std::mutex m;
    std::condition_variable cv;
    bool got_frame0 = false;
    bool got_frame5 = false;

    sched.setCallbacks({
        .on_frame_ready =
            [&](FrameDelivery d) {
                std::scoped_lock lock(m);
                if (d.frame_number == 0 && d.frame) got_frame0 = true;
                if (d.frame_number == 5 && d.frame) got_frame5 = true;
                cv.notify_all();
            },
    });

    (void)sched.compileScript("BlankClip(length=30, width=320, height=240, pixel_type=\"YV12\")\n");
    {
        std::unique_lock lock(m);
        REQUIRE(cv.wait_for(lock, std::chrono::seconds(10), [&] { return got_frame0; }));
    }
    (void)sched.seek(5);
    {
        std::unique_lock lock(m);
        REQUIRE(cv.wait_for(lock, std::chrono::seconds(10), [&] { return got_frame5; }));
    }
    sched.shutdown();
}
