#pragma once

#include "avs/AvsError.h"
#include "avs/AvsLibrary.h"
#include "avs/AvsPixelFormat.h"
#include "avs/FrameBuffer.h"

#include <cstdint>
#include <expected>
#include <memory>

namespace avsprism::avs {

struct ClipInfo {
    int width = 0;
    int height = 0;
    std::uint32_t fps_num = 0;
    std::uint32_t fps_den = 1;
    int num_frames = 0;
    PixelFormatInfo format;
    bool has_video = false;
    bool has_audio = false;
    int audio_sample_rate = 0;
    int audio_channels = 0;
    int audio_sample_type = 0;
    std::int64_t num_audio_samples = 0;
    std::uint32_t audio_channel_mask = 0;
    bool is_field_based = false;
    bool is_tff = false;
    bool is_bff = false;

    [[nodiscard]] double fps() const noexcept {
        return (fps_den > 0) ? (static_cast<double>(fps_num) / static_cast<double>(fps_den)) : 0.0;
    }

    [[nodiscard]] double durationSeconds() const noexcept {
        const double rate = fps();
        return (rate > 0.0 && num_frames > 0) ? (static_cast<double>(num_frames) / rate) : 0.0;
    }
};

class AvsClip final {
public:
    ~AvsClip();

    AvsClip(const AvsClip&) = delete;
    AvsClip& operator=(const AvsClip&) = delete;
    AvsClip(AvsClip&&) = delete;
    AvsClip& operator=(AvsClip&&) = delete;

    [[nodiscard]] static std::unique_ptr<AvsClip> adopt(std::shared_ptr<AvsLibrary> library,
                                                        AVS_ScriptEnvironment* raw_env,
                                                        std::shared_ptr<const void> env_keepalive,
                                                        AVS_Clip* raw_clip);

    [[nodiscard]] AVS_Clip* raw() const noexcept { return clip_; }
    [[nodiscard]] const ClipInfo& info() const noexcept { return info_; }

    [[nodiscard]] std::expected<std::shared_ptr<FrameBuffer>, ScriptError> getFrame(
        int frame_number, std::uint64_t revision = 0) const;

    [[nodiscard]] std::expected<void, ScriptError> getAudio(void* buffer,
                                                            std::int64_t start_sample,
                                                            std::int64_t sample_count) const;

    [[nodiscard]] bool getParity(int frame_number) const noexcept;
    [[nodiscard]] int queryMtMode() const noexcept;

private:
    AvsClip(std::shared_ptr<AvsLibrary> library, AVS_ScriptEnvironment* raw_env,
            std::shared_ptr<const void> env_keepalive, AVS_Clip* raw_clip) noexcept;

    void extractFrameProperties(const AVS_VideoFrame* frame, FrameProperties& out) const;

    std::shared_ptr<AvsLibrary> library_;
    AVS_ScriptEnvironment* raw_env_ = nullptr;
    std::shared_ptr<const void> env_keepalive_;
    AVS_Clip* clip_ = nullptr;
    ClipInfo info_;
};

}  // namespace avsprism::avs
