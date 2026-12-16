#pragma once

#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "avs/AvsError.h"
#include "avs/FrameBuffer.h"
#include "avs/PluginCatalog.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace avsprism::engine {

struct CompileOutcome {
    std::uint64_t revision = 0;
    avs::EvalValueKind value_kind = avs::EvalValueKind::Void;
    std::optional<avs::ClipInfo> clip_info;
    std::string display_value;
    std::vector<avs::FunctionSignature> discovered_plugins;
    double compile_ms = 0.0;
};

// Pluggable session contract implemented by InProcessSession (zero-copy + SEH)
// and future OutOfProcessSession (AvsPrismWorker.exe + shared memory IPC).
// Implementations are invoked sequentially from a dedicated per-tab worker thread.
class ISessionBackend {
public:
    virtual ~ISessionBackend() = default;

    virtual void setAutoloadDirs(std::vector<std::filesystem::path> dirs) = 0;
    virtual void setMemoryMaxMb(int megabytes) = 0;

    [[nodiscard]] virtual std::expected<CompileOutcome, avs::ScriptError> compileScript(
        std::string_view script_utf8, const std::filesystem::path& script_path,
        std::uint64_t revision) = 0;

    [[nodiscard]] virtual std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError>
    decodeFrame(int frame_number, std::uint64_t revision) = 0;

    [[nodiscard]] virtual std::expected<void, avs::ScriptError> readAudio(
        void* buffer, std::int64_t start_sample, std::int64_t sample_count) = 0;

    [[nodiscard]] virtual std::expected<std::string, avs::ScriptError> dumpFilterGraph(
        int mode = 0) = 0;

    [[nodiscard]] virtual std::optional<avs::ClipInfo> clipInfo() const = 0;
    virtual void reset() = 0;
    // Thread-safe non-blocking abort hook called during scheduler shutdown to cancel pending I/O.
    virtual void requestAbort() noexcept {}
};

}  // namespace avsprism::engine
