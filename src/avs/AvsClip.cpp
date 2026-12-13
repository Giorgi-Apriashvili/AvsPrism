#include "avs/AvsClip.h"
#include "avs/AvsSehGuard.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace avsprism::avs {

namespace {

struct VideoFrameGuard {
    const AVS_Library* api = nullptr;
    AVS_VideoFrame* frame = nullptr;

    ~VideoFrameGuard() {
        if (api != nullptr && frame != nullptr && api->avs_release_video_frame != nullptr) {
            api->avs_release_video_frame(frame);
        }
    }
};

ClipInfo buildClipInfo(const AVS_Library* api, AVS_Clip* clip) noexcept {
    ClipInfo info;
    if (api == nullptr || clip == nullptr || api->avs_get_video_info == nullptr) {
        return info;
    }
    const AVS_VideoInfo* vi = api->avs_get_video_info(clip);
    if (vi == nullptr) {
        return info;
    }

    info.width = vi->width;
    info.height = vi->height;
    info.fps_num = vi->fps_numerator;
    info.fps_den = vi->fps_denominator;
    info.num_frames = vi->num_frames;
    info.format = describePixelFormat(vi->pixel_type);
    info.has_video = avs_has_video(vi) != 0;
    info.has_audio = avs_has_audio(vi) != 0;
    info.audio_sample_rate = vi->audio_samples_per_second;
    info.audio_channels = vi->nchannels;
    info.audio_sample_type = vi->sample_type;
    info.num_audio_samples = vi->num_audio_samples;
    info.is_field_based = avs_is_field_based(vi) != 0;
    info.is_tff = avs_is_tff(vi) != 0;
    info.is_bff = avs_is_bff(vi) != 0;
    if (api->avs_is_channel_mask_known != nullptr && api->avs_get_channel_mask != nullptr &&
        api->avs_is_channel_mask_known(vi) != 0) {
        info.audio_channel_mask = api->avs_get_channel_mask(vi);
    }
    return info;
}

}  // namespace

AvsClip::AvsClip(std::shared_ptr<AvsLibrary> library, AVS_ScriptEnvironment* raw_env,
                 std::shared_ptr<const void> env_keepalive, AVS_Clip* raw_clip) noexcept
    : library_(std::move(library)),
      raw_env_(raw_env),
      env_keepalive_(std::move(env_keepalive)),
      clip_(raw_clip),
      info_(buildClipInfo(library_ ? library_->raw() : nullptr, raw_clip)) {}

AvsClip::~AvsClip() {
    if (clip_ != nullptr && library_ != nullptr && library_->raw() != nullptr &&
        library_->raw()->avs_release_clip != nullptr) {
        const auto* api = library_->raw();
        AVS_Clip* c = clip_;
        (void)sehInvoke([api, c]() { api->avs_release_clip(c); });
        clip_ = nullptr;
    }
}

std::unique_ptr<AvsClip> AvsClip::adopt(std::shared_ptr<AvsLibrary> library,
                                        AVS_ScriptEnvironment* raw_env,
                                        std::shared_ptr<const void> env_keepalive,
                                        AVS_Clip* raw_clip) {
    if (!library || raw_env == nullptr || raw_clip == nullptr) {
        return nullptr;
    }
    return std::unique_ptr<AvsClip>(
        new AvsClip(std::move(library), raw_env, std::move(env_keepalive), raw_clip));
}

void AvsClip::extractFrameProperties(const AVS_VideoFrame* frame, FrameProperties& out) const {
    const auto* api = library_->raw();
    const auto& caps = library_->capabilities();
    if (!caps.has_v9 || api->avs_get_frame_props_ro == nullptr ||
        api->avs_prop_num_keys == nullptr || api->avs_prop_get_key == nullptr ||
        api->avs_prop_get_type == nullptr || api->avs_prop_num_elements == nullptr) {
        return;
    }

    const AVS_Map* map = api->avs_get_frame_props_ro(raw_env_, frame);
    if (map == nullptr) {
        return;
    }

    const int num_keys = api->avs_prop_num_keys(raw_env_, map);
    for (int k = 0; k < num_keys; ++k) {
        const char* key = api->avs_prop_get_key(raw_env_, map, k);
        if (key == nullptr) {
            continue;
        }
        const char type = api->avs_prop_get_type(raw_env_, map, key);
        const int count = api->avs_prop_num_elements(raw_env_, map, key);
        if (count <= 0) {
            continue;
        }

        FramePropertyValue val;
        val.element_count = count;

        switch (type) {
            case AVS_PROPTYPE_INT: {
                val.kind = FramePropertyValue::Kind::Int;
                val.ints.reserve(static_cast<std::size_t>(count));
                for (int i = 0; i < count; ++i) {
                    int err = 0;
                    const std::int64_t v = api->avs_prop_get_int(raw_env_, map, key, i, &err);
                    if (err == AVS_GETPROPERROR_SUCCESS) {
                        val.ints.push_back(v);
                    }
                }
                break;
            }
            case AVS_PROPTYPE_FLOAT: {
                val.kind = FramePropertyValue::Kind::Float;
                val.floats.reserve(static_cast<std::size_t>(count));
                for (int i = 0; i < count; ++i) {
                    int err = 0;
                    const double v = api->avs_prop_get_float(raw_env_, map, key, i, &err);
                    if (err == AVS_GETPROPERROR_SUCCESS) {
                        val.floats.push_back(v);
                    }
                }
                break;
            }
            case AVS_PROPTYPE_DATA: {
                if (!caps.has_v9_1 || api->avs_prop_get_data == nullptr ||
                    api->avs_prop_get_data_size == nullptr) {
                    continue;
                }
                bool is_binary = false;
                if (caps.has_v11 && api->avs_prop_get_data_type_hint != nullptr) {
                    int hint_err = 0;
                    const int hint =
                        api->avs_prop_get_data_type_hint(raw_env_, map, key, 0, &hint_err);
                    if (hint_err == AVS_GETPROPERROR_SUCCESS &&
                        hint == AVS_PROPDATATYPEHINT_BINARY) {
                        is_binary = true;
                    }
                }
                val.kind = is_binary ? FramePropertyValue::Kind::Binary
                                     : FramePropertyValue::Kind::Utf8String;
                for (int i = 0; i < count; ++i) {
                    int sz_err = 0;
                    int data_err = 0;
                    const int sz = api->avs_prop_get_data_size(raw_env_, map, key, i, &sz_err);
                    const char* ptr = api->avs_prop_get_data(raw_env_, map, key, i, &data_err);
                    if (sz_err != AVS_GETPROPERROR_SUCCESS ||
                        data_err != AVS_GETPROPERROR_SUCCESS || ptr == nullptr || sz < 0) {
                        continue;
                    }
                    if (is_binary) {
                        std::vector<std::uint8_t> blob(static_cast<std::size_t>(sz));
                        if (sz > 0) {
                            std::memcpy(blob.data(), ptr, static_cast<std::size_t>(sz));
                        }
                        val.binaries.push_back(std::move(blob));
                    } else {
                        val.strings.emplace_back(ptr, static_cast<std::size_t>(sz));
                    }
                }
                break;
            }
            case AVS_PROPTYPE_CLIP: val.kind = FramePropertyValue::Kind::Clip; break;
            case AVS_PROPTYPE_FRAME: val.kind = FramePropertyValue::Kind::Frame; break;
            default: continue;
        }
        out.set(key, std::move(val));
    }
}

std::expected<std::shared_ptr<FrameBuffer>, ScriptError> AvsClip::getFrame(
    int frame_number, std::uint64_t revision) const {
    if (!info_.has_video || info_.num_frames <= 0) {
        return std::unexpected(ScriptError{.message = "Clip has no video stream"});
    }
    const int clamped = std::clamp(frame_number, 0, info_.num_frames - 1);
    const auto* api = library_->raw();

    auto frame_res = sehInvoke([api, clip = clip_, clamped]() -> AVS_VideoFrame* {
        return api->avs_get_frame(clip, clamped);
    });
    if (!frame_res.has_value()) {
        return std::unexpected(ScriptError{.message = frame_res.error(),
                                           .raw_message = frame_res.error(),
                                           .is_hardware_fault = true});
    }

    VideoFrameGuard guard{api, *frame_res};
    if (api->avs_clip_get_error != nullptr) {
        if (const char* clip_err = api->avs_clip_get_error(clip_); clip_err != nullptr) {
            return std::unexpected(parseAvsError(clip_err));
        }
    }
    if (guard.frame == nullptr) {
        return std::unexpected(
            ScriptError{.message = std::format("avs_get_frame({}) returned null", clamped)});
    }

    PixelFormatInfo frame_fmt = info_.format;
    if (library_->capabilities().has_v10 && api->avs_video_frame_get_pixel_type != nullptr) {
        const int pt = api->avs_video_frame_get_pixel_type(guard.frame);
        if (pt != AVS_CS_UNKNOWN) {
            frame_fmt = describePixelFormat(pt);
        }
    }
    if (!frame_fmt.isValid()) {
        return std::unexpected(ScriptError{.message = "Unsupported AviSynth pixel format"});
    }

    auto buffer = FrameBuffer::allocate(clamped, info_.width, info_.height, frame_fmt, revision);
    if (!buffer) {
        return std::unexpected(ScriptError{.message = "Failed to allocate FrameBuffer"});
    }

    for (int p = 0; p < static_cast<int>(frame_fmt.num_planes); ++p) {
        const int avs_plane = frame_fmt.avs_plane_ids[static_cast<std::size_t>(p)];
        const BYTE* src = api->avs_get_read_ptr_p(guard.frame, avs_plane);
        const int src_pitch = api->avs_get_pitch_p(guard.frame, avs_plane);
        const int src_row_size = api->avs_get_row_size_p(guard.frame, avs_plane);
        const int src_height = api->avs_get_height_p(guard.frame, avs_plane);

        const auto& dst_layout = buffer->planes[static_cast<std::size_t>(p)];
        if (src == nullptr || src_pitch <= 0 || src_row_size <= 0 || src_height <= 0) {
            return std::unexpected(
                ScriptError{.message = std::format("Invalid plane {} returned by filter", p)});
        }

        const int copy_rows = std::min(src_height, dst_layout.height);
        const int copy_bytes = std::min(src_row_size, dst_layout.row_bytes);
        std::uint8_t* dst = buffer->mutablePlaneRow(p, 0);
        if (src_pitch == dst_layout.pitch && copy_bytes == dst_layout.pitch) {
            std::memcpy(dst, src, static_cast<std::size_t>(dst_layout.pitch) * copy_rows);
        } else {
            for (int y = 0; y < copy_rows; ++y) {
                std::memcpy(dst + static_cast<std::size_t>(y) * dst_layout.pitch,
                            src + static_cast<std::size_t>(y) * src_pitch,
                            static_cast<std::size_t>(copy_bytes));
            }
        }
    }

    extractFrameProperties(guard.frame, buffer->properties);
    return buffer;
}

std::expected<void, ScriptError> AvsClip::getAudio(void* buffer, std::int64_t start_sample,
                                                   std::int64_t sample_count) const {
    if (!info_.has_audio) {
        return std::unexpected(ScriptError{.message = "Clip has no audio stream"});
    }
    if (buffer == nullptr || sample_count <= 0) {
        return {};
    }
    const auto* api = library_->raw();
    auto res = sehInvoke([api, clip = clip_, buffer, start_sample, sample_count]() {
        api->avs_get_audio(clip, buffer, start_sample, sample_count);
    });
    if (!res.has_value()) {
        return std::unexpected(ScriptError{.message = res.error(),
                                           .raw_message = res.error(),
                                           .is_hardware_fault = true});
    }
    if (api->avs_clip_get_error != nullptr) {
        if (const char* err = api->avs_clip_get_error(clip_); err != nullptr) {
            return std::unexpected(parseAvsError(err));
        }
    }
    return {};
}

bool AvsClip::getParity(int frame_number) const noexcept {
    if (library_ == nullptr || library_->raw() == nullptr ||
        library_->raw()->avs_get_parity == nullptr || clip_ == nullptr) {
        return false;
    }
    return library_->raw()->avs_get_parity(clip_, frame_number) != 0;
}

int AvsClip::queryMtMode() const noexcept {
    if (library_ == nullptr || library_->raw() == nullptr ||
        library_->raw()->avs_set_cache_hints == nullptr || clip_ == nullptr) {
        return AVS_MT_INVALID;
    }
    return library_->raw()->avs_set_cache_hints(clip_, AVS_CACHE_GET_MTMODE, 0);
}

}  // namespace avsprism::avs
