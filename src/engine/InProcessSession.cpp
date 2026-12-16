#include "engine/InProcessSession.h"
#include "engine/SliderParser.h"

#include <chrono>

namespace avsprism::engine {

InProcessSession::InProcessSession(std::shared_ptr<avs::AvsLibrary> library)
    : library_(std::move(library)) {}

InProcessSession::~InProcessSession() {
    reset();
}

void InProcessSession::setAutoloadDirs(std::vector<std::filesystem::path> dirs) {
    autoload_dirs_ = std::move(dirs);
}

void InProcessSession::setMemoryMaxMb(int megabytes) {
    memory_max_mb_ = megabytes;
    if (env_ && memory_max_mb_ > 0) {
        env_->setMemoryMax(memory_max_mb_);
    }
}

std::expected<CompileOutcome, avs::ScriptError> InProcessSession::compileScript(
    std::string_view script_utf8, const std::filesystem::path& script_path,
    std::uint64_t revision) {
    const auto t0 = std::chrono::steady_clock::now();
    std::unique_lock<std::recursive_mutex> lifecycle_lock;
    if (library_) {
        lifecycle_lock = std::unique_lock<std::recursive_mutex>(library_->lifecycleMutex());
    }

    // Release previous clip before tearing down previous environment for clean reload.
    clip_.reset();
    env_.reset();
    {
        std::scoped_lock lock(info_mutex_);
        cached_info_.reset();
    }

    auto new_env = avs::AvsEnvironment::create(library_);
    if (!new_env.has_value()) {
        return std::unexpected(std::move(new_env.error()));
    }

    if (memory_max_mb_ > 0) {
        (*new_env)->setMemoryMax(memory_max_mb_);
    }
    for (const auto& dir : autoload_dirs_) {
        (void)(*new_env)->addAutoloadDir(dir);
    }

    if (!catalog_seeded_) {
        session_catalog_.populateFromEnvironment(**new_env);
        catalog_seeded_ = true;
    }

    const std::string processed_script = SliderParser::preprocessForAviSynth(script_utf8);
    auto eval_res = (*new_env)->evalScript(processed_script, script_path);
    if (!eval_res.has_value()) {
        return std::unexpected(std::move(eval_res.error()));
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    CompileOutcome outcome;
    outcome.revision = revision;
    outcome.value_kind = eval_res->kind;
    outcome.display_value = std::move(eval_res->display_value);
    outcome.compile_ms = ms;
    outcome.discovered_plugins = session_catalog_.mergeFromEnvironment(**new_env);

    env_ = std::move(*new_env);
    active_revision_ = revision;

    if (eval_res->clip) {
        outcome.clip_info = eval_res->clip->info();
        {
            std::scoped_lock lock(info_mutex_);
            cached_info_ = outcome.clip_info;
        }
        clip_ = std::move(eval_res->clip);
    }

    return outcome;
}

std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> InProcessSession::decodeFrame(
    int frame_number, std::uint64_t revision) {
    if (!clip_ || revision != active_revision_) {
        return std::unexpected(avs::ScriptError{.message = "No active clip for requested revision"});
    }
    return clip_->getFrame(frame_number, revision);
}

std::expected<void, avs::ScriptError> InProcessSession::readAudio(void* buffer,
                                                                  std::int64_t start_sample,
                                                                  std::int64_t sample_count) {
    if (!clip_) {
        return std::unexpected(avs::ScriptError{.message = "No active clip for audio read"});
    }
    return clip_->getAudio(buffer, start_sample, sample_count);
}

std::expected<std::string, avs::ScriptError> InProcessSession::dumpFilterGraph(int mode) {
    if (!env_ || !clip_) {
        return std::unexpected(avs::ScriptError{.message = "No active clip for filter graph dump"});
    }
    return env_->dumpFilterGraph(*clip_, mode);
}

std::optional<avs::ClipInfo> InProcessSession::clipInfo() const {
    std::scoped_lock lock(info_mutex_);
    return cached_info_;
}

void InProcessSession::reset() {
    std::unique_lock<std::recursive_mutex> lifecycle_lock;
    if (library_) {
        lifecycle_lock = std::unique_lock<std::recursive_mutex>(library_->lifecycleMutex());
    }
    clip_.reset();
    env_.reset();
    active_revision_ = 0;
    std::scoped_lock lock(info_mutex_);
    cached_info_.reset();
}

}  // namespace avsprism::engine
