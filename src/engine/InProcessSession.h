#pragma once

#include "avs/AvsLibrary.h"
#include "engine/ISessionBackend.h"

#include <memory>
#include <mutex>

namespace avsprism::engine {

class InProcessSession final : public ISessionBackend {
public:
    explicit InProcessSession(std::shared_ptr<avs::AvsLibrary> library);
    ~InProcessSession() override;

    void setAutoloadDirs(std::vector<std::filesystem::path> dirs) override;
    void setMemoryMaxMb(int megabytes) override;

    [[nodiscard]] std::expected<CompileOutcome, avs::ScriptError> compileScript(
        std::string_view script_utf8, const std::filesystem::path& script_path,
        std::uint64_t revision) override;

    [[nodiscard]] std::expected<std::shared_ptr<avs::FrameBuffer>, avs::ScriptError> decodeFrame(
        int frame_number, std::uint64_t revision) override;

    [[nodiscard]] std::expected<void, avs::ScriptError> readAudio(
        void* buffer, std::int64_t start_sample, std::int64_t sample_count) override;

    [[nodiscard]] std::expected<std::string, avs::ScriptError> dumpFilterGraph(
        int mode = 0) override;

    [[nodiscard]] std::optional<avs::ClipInfo> clipInfo() const override;
    void reset() override;

private:
    std::shared_ptr<avs::AvsLibrary> library_;
    std::vector<std::filesystem::path> autoload_dirs_;
    int memory_max_mb_ = 0;

    std::shared_ptr<avs::AvsEnvironment> env_;
    std::unique_ptr<avs::AvsClip> clip_;
    avs::PluginCatalog session_catalog_;
    bool catalog_seeded_ = false;
    std::uint64_t active_revision_ = 0;

    mutable std::mutex info_mutex_;
    std::optional<avs::ClipInfo> cached_info_;
};

}  // namespace avsprism::engine
