#include "engine/OutOfProcessSession.h"

#include <cstring>

namespace avsprism::engine {

namespace {

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

int avsSampleBytesPerChannel(int sample_type) noexcept {
    switch (sample_type) {
        case 1: return 1;   // AVS_SAMPLE_INT8
        case 2: return 2;   // AVS_SAMPLE_INT16
        case 4: return 3;   // AVS_SAMPLE_INT24
        case 8: return 4;   // AVS_SAMPLE_INT32
        case 16: return 4;  // AVS_SAMPLE_FLOAT
        default: return 0;
    }
}

}  // namespace

std::expected<CompileOutcome, avs::ScriptError> OutOfProcessSession::compileScript(
    std::string_view script_utf8, const std::filesystem::path& script_path,
    std::uint64_t revision) {
#ifdef _WIN32
    {
        std::scoped_lock lock(info_mutex_);
        cached_info_.reset();
    }
    if (auto s = ensureWorkerStarted(); !s.has_value()) {
        return std::unexpected(avs::ScriptError{.message = s.error()});
    }
    if (config_dirty_) {
        if (auto c = pushConfigToWorker(); !c.has_value()) {
            return std::unexpected(handleTransportFailure("SetConfig", c.error()));
        }
    }

    ipc::BinaryWriter w;
    w.writeU64(revision);
    w.writeString(script_utf8);
    w.writeString(pathToUtf8(script_path));

    if (auto sr = ipc::sendPipeMessage(pipe_, ipc::MsgType::CompileScript, w.data());
        !sr.has_value()) {
        return std::unexpected(handleTransportFailure("script compilation", sr.error().message));
    }
    auto rr = ipc::recvPipeMessage(pipe_);
    if (!rr.has_value()) {
        return std::unexpected(handleTransportFailure("script compilation", rr.error().message));
    }

    ipc::BinaryReader r(rr->second);
    if (rr->first == ipc::MsgType::ResponseError) {
        avs::ScriptError err;
        if (!ipc::readScriptError(r, err)) {
            err.message = "Worker returned malformed ScriptError";
        }
        return std::unexpected(std::move(err));
    }
    if (rr->first != ipc::MsgType::ResponseOk) {
        return std::unexpected(
            handleTransportFailure("script compilation", "Unexpected IPC response type"));
    }

    CompileOutcome outcome;
    if (!ipc::readCompileOutcome(r, outcome)) {
        return std::unexpected(avs::ScriptError{.message = "Malformed CompileOutcome from worker"});
    }
    active_revision_ = revision;
    if (outcome.clip_info.has_value()) {
        std::scoped_lock lock(info_mutex_);
        cached_info_ = outcome.clip_info;
    }
    return outcome;
#else
    (void)script_utf8;
    (void)script_path;
    (void)revision;
    return std::unexpected(avs::ScriptError{.message = "Unsupported platform"});
#endif
}

std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> OutOfProcessSession::decodeFrame(
    int frame_number, std::uint64_t revision) {
#ifdef _WIN32
    if (!isWorkerAlive() || revision != active_revision_) {
        return std::unexpected(
            avs::ScriptError{.message = "No active clip for requested revision"});
    }

    ipc::BinaryWriter w;
    w.writeI32(frame_number);
    w.writeU64(revision);
    if (auto sr = ipc::sendPipeMessage(pipe_, ipc::MsgType::DecodeFrame, w.data());
        !sr.has_value()) {
        return std::unexpected(handleTransportFailure("frame decode", sr.error().message));
    }
    auto rr = ipc::recvPipeMessage(pipe_);
    if (!rr.has_value()) {
        return std::unexpected(handleTransportFailure("frame decode", rr.error().message));
    }

    ipc::BinaryReader r(rr->second);
    if (rr->first == ipc::MsgType::ResponseError) {
        avs::ScriptError err;
        if (!ipc::readScriptError(r, err)) {
            err.message = "Worker returned malformed frame decode error";
        }
        return std::unexpected(std::move(err));
    }
    if (rr->first != ipc::MsgType::ResponseOk) {
        return std::unexpected(handleTransportFailure("frame decode", "Unexpected IPC response"));
    }

    ipc::DecodeFrameMeta meta;
    if (!ipc::readDecodeFrameMeta(r, meta)) {
        return std::unexpected(avs::ScriptError{.message = "Malformed DecodeFrameMeta from worker"});
    }

    if (auto opened = shm_ring_.openConsumerEpoch(shm_prefix_, meta.shm_epoch,
                                                  static_cast<std::size_t>(meta.shm_slot_bytes));
        !opened.has_value()) {
        return std::unexpected(avs::ScriptError{.message = opened.error()});
    }
    const std::uint8_t* src = shm_ring_.slot(meta.slot_index);
    if (src == nullptr || meta.storage_bytes > shm_ring_.slotBytes()) {
        return std::unexpected(
            avs::ScriptError{.message = "Invalid shared memory frame slot bounds"});
    }

    const auto fmt = avs::describePixelFormat(meta.pixel_type);
    auto fb = std::make_shared<avs::FrameBuffer>();
    fb->frame_number = meta.frame_number;
    fb->revision = meta.revision;
    fb->width = meta.width;
    fb->height = meta.height;
    fb->format = fmt;
    fb->planes = meta.planes;
    fb->storage.resize(static_cast<std::size_t>(meta.storage_bytes));
    if (meta.storage_bytes > 0) {
        std::memcpy(fb->storage.data(), src, static_cast<std::size_t>(meta.storage_bytes));
    }
    fb->properties = std::move(meta.properties);
    return fb;
#else
    (void)frame_number;
    (void)revision;
    return std::unexpected(avs::ScriptError{.message = "Unsupported platform"});
#endif
}

std::expected<void, avs::ScriptError> OutOfProcessSession::readAudio(void* buffer,
                                                                     std::int64_t start_sample,
                                                                     std::int64_t sample_count) {
#ifdef _WIN32
    if (buffer == nullptr || sample_count <= 0) {
        return {};
    }
    std::optional<avs::ClipInfo> ci;
    {
        std::scoped_lock lock(info_mutex_);
        ci = cached_info_;
    }
    if (!isWorkerAlive() || !ci.has_value() || !ci->has_audio) {
        return std::unexpected(avs::ScriptError{.message = "No active clip for audio read"});
    }
    const int bpc = avsSampleBytesPerChannel(ci->audio_sample_type);
    if (bpc <= 0 || ci->audio_channels <= 0) {
        return std::unexpected(avs::ScriptError{.message = "Unsupported audio sample format"});
    }
    const std::uint64_t total_bytes = static_cast<std::uint64_t>(sample_count) *
                                      static_cast<std::uint64_t>(bpc) *
                                      static_cast<std::uint64_t>(ci->audio_channels);

    ipc::BinaryWriter w;
    w.writeI64(start_sample);
    w.writeI64(sample_count);
    w.writeU64(total_bytes);
    if (auto sr = ipc::sendPipeMessage(pipe_, ipc::MsgType::ReadAudio, w.data()); !sr.has_value()) {
        return std::unexpected(handleTransportFailure("audio read", sr.error().message));
    }
    auto rr = ipc::recvPipeMessage(pipe_);
    if (!rr.has_value()) {
        return std::unexpected(handleTransportFailure("audio read", rr.error().message));
    }

    ipc::BinaryReader r(rr->second);
    if (rr->first == ipc::MsgType::ResponseError) {
        avs::ScriptError err;
        if (!ipc::readScriptError(r, err)) {
            err.message = "Worker audio read error";
        }
        return std::unexpected(std::move(err));
    }
    std::uint32_t epoch = 0;
    std::uint32_t slot_idx = 0;
    std::uint64_t slot_bytes = 0;
    std::uint64_t got_bytes = 0;
    if (rr->first != ipc::MsgType::ResponseOk || !r.readU32(epoch) || !r.readU32(slot_idx) ||
        !r.readU64(slot_bytes) || !r.readU64(got_bytes) || got_bytes != total_bytes) {
        return std::unexpected(avs::ScriptError{.message = "Malformed ReadAudio response"});
    }
    if (auto opened = shm_ring_.openConsumerEpoch(shm_prefix_, epoch,
                                                  static_cast<std::size_t>(slot_bytes));
        !opened.has_value()) {
        return std::unexpected(avs::ScriptError{.message = opened.error()});
    }
    const std::uint8_t* src = shm_ring_.slot(slot_idx);
    if (src == nullptr || got_bytes > shm_ring_.slotBytes()) {
        return std::unexpected(avs::ScriptError{.message = "Invalid audio shared memory slot"});
    }
    std::memcpy(buffer, src, static_cast<std::size_t>(got_bytes));
    return {};
#else
    (void)buffer;
    (void)start_sample;
    (void)sample_count;
    return std::unexpected(avs::ScriptError{.message = "Unsupported platform"});
#endif
}

std::expected<std::string, avs::ScriptError> OutOfProcessSession::dumpFilterGraph(int mode) {
#ifdef _WIN32
    if (!isWorkerAlive()) {
        return std::unexpected(
            avs::ScriptError{.message = "No active clip for filter graph dump"});
    }
    ipc::BinaryWriter w;
    w.writeI32(mode);
    if (auto sr = ipc::sendPipeMessage(pipe_, ipc::MsgType::DumpFilterGraph, w.data());
        !sr.has_value()) {
        return std::unexpected(handleTransportFailure("filter graph dump", sr.error().message));
    }
    auto rr = ipc::recvPipeMessage(pipe_);
    if (!rr.has_value()) {
        return std::unexpected(handleTransportFailure("filter graph dump", rr.error().message));
    }
    ipc::BinaryReader r(rr->second);
    if (rr->first == ipc::MsgType::ResponseError) {
        avs::ScriptError err;
        if (!ipc::readScriptError(r, err)) {
            err.message = "Worker filter graph error";
        }
        return std::unexpected(std::move(err));
    }
    std::string graph;
    if (rr->first != ipc::MsgType::ResponseOk || !r.readString(graph)) {
        return std::unexpected(avs::ScriptError{.message = "Malformed DumpFilterGraph response"});
    }
    return graph;
#else
    (void)mode;
    return std::unexpected(avs::ScriptError{.message = "Unsupported platform"});
#endif
}

std::optional<avs::ClipInfo> OutOfProcessSession::clipInfo() const {
    std::scoped_lock lock(info_mutex_);
    return cached_info_;
}

void OutOfProcessSession::reset() {
#ifdef _WIN32
    if (aborting_.load(std::memory_order_acquire)) {
        shutdownWorker(/*graceful=*/false);
    } else if (isWorkerAlive()) {
        if (ipc::sendPipeMessage(pipe_, ipc::MsgType::Reset, {}).has_value()) {
            (void)ipc::recvPipeMessage(pipe_);
        }
    }
#endif
    active_revision_ = 0;
    std::scoped_lock lock(info_mutex_);
    cached_info_.reset();
}

}  // namespace avsprism::engine
