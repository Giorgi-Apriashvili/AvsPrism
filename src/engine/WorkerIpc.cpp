#include "engine/WorkerIpc.h"

#include <cstring>

namespace avsprism::engine::ipc {

void BinaryWriter::writeU8(std::uint8_t v) {
    buf_.push_back(v);
}

void BinaryWriter::writeU16(std::uint16_t v) {
    const std::size_t off = buf_.size();
    buf_.resize(off + sizeof(v));
    std::memcpy(buf_.data() + off, &v, sizeof(v));
}

void BinaryWriter::writeU32(std::uint32_t v) {
    const std::size_t off = buf_.size();
    buf_.resize(off + sizeof(v));
    std::memcpy(buf_.data() + off, &v, sizeof(v));
}

void BinaryWriter::writeI32(std::int32_t v) {
    writeU32(static_cast<std::uint32_t>(v));
}

void BinaryWriter::writeU64(std::uint64_t v) {
    const std::size_t off = buf_.size();
    buf_.resize(off + sizeof(v));
    std::memcpy(buf_.data() + off, &v, sizeof(v));
}

void BinaryWriter::writeI64(std::int64_t v) {
    writeU64(static_cast<std::uint64_t>(v));
}

void BinaryWriter::writeF64(double v) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    writeU64(bits);
}

void BinaryWriter::writeString(std::string_view s) {
    writeU32(static_cast<std::uint32_t>(s.size()));
    if (!s.empty()) {
        const std::size_t off = buf_.size();
        buf_.resize(off + s.size());
        std::memcpy(buf_.data() + off, s.data(), s.size());
    }
}

void BinaryWriter::writeBytes(std::span<const std::uint8_t> bytes) {
    writeU32(static_cast<std::uint32_t>(bytes.size()));
    if (!bytes.empty()) {
        const std::size_t off = buf_.size();
        buf_.resize(off + bytes.size());
        std::memcpy(buf_.data() + off, bytes.data(), bytes.size());
    }
}

bool BinaryReader::readU8(std::uint8_t& out) noexcept {
    if (remaining() < 1) return false;
    out = data_[pos_++];
    return true;
}

bool BinaryReader::readU16(std::uint16_t& out) noexcept {
    if (remaining() < sizeof(out)) return false;
    std::memcpy(&out, data_.data() + pos_, sizeof(out));
    pos_ += sizeof(out);
    return true;
}

bool BinaryReader::readU32(std::uint32_t& out) noexcept {
    if (remaining() < sizeof(out)) return false;
    std::memcpy(&out, data_.data() + pos_, sizeof(out));
    pos_ += sizeof(out);
    return true;
}

bool BinaryReader::readI32(std::int32_t& out) noexcept {
    std::uint32_t u = 0;
    if (!readU32(u)) return false;
    out = static_cast<std::int32_t>(u);
    return true;
}

bool BinaryReader::readU64(std::uint64_t& out) noexcept {
    if (remaining() < sizeof(out)) return false;
    std::memcpy(&out, data_.data() + pos_, sizeof(out));
    pos_ += sizeof(out);
    return true;
}

bool BinaryReader::readI64(std::int64_t& out) noexcept {
    std::uint64_t u = 0;
    if (!readU64(u)) return false;
    out = static_cast<std::int64_t>(u);
    return true;
}

bool BinaryReader::readF64(double& out) noexcept {
    std::uint64_t bits = 0;
    if (!readU64(bits)) return false;
    std::memcpy(&out, &bits, sizeof(out));
    return true;
}

bool BinaryReader::readBool(bool& out) noexcept {
    std::uint8_t v = 0;
    if (!readU8(v)) return false;
    out = (v != 0);
    return true;
}

bool BinaryReader::readString(std::string& out, std::size_t max_len) {
    std::uint32_t len = 0;
    if (!readU32(len) || len > max_len || remaining() < len) return false;
    out.assign(reinterpret_cast<const char*>(data_.data() + pos_), len);
    pos_ += len;
    return true;
}

bool BinaryReader::readBytes(std::vector<std::uint8_t>& out, std::size_t max_len) {
    std::uint32_t len = 0;
    if (!readU32(len) || len > max_len || remaining() < len) return false;
    out.resize(len);
    if (len > 0) {
        std::memcpy(out.data(), data_.data() + pos_, len);
        pos_ += len;
    }
    return true;
}

void writeScriptError(BinaryWriter& w, const avs::ScriptError& err) {
    w.writeString(err.message);
    w.writeString(err.file);
    w.writeI32(err.line);
    w.writeI32(err.column);
}

bool readScriptError(BinaryReader& r, avs::ScriptError& out) {
    return r.readString(out.message) && r.readString(out.file) && r.readI32(out.line) &&
           r.readI32(out.column);
}

void writeClipInfo(BinaryWriter& w, const avs::ClipInfo& info) {
    w.writeI32(info.width);
    w.writeI32(info.height);
    w.writeU32(info.fps_num);
    w.writeU32(info.fps_den);
    w.writeI32(info.num_frames);
    w.writeI32(info.format.avs_pixel_type);
    w.writeBool(info.has_video);
    w.writeBool(info.has_audio);
    w.writeI32(info.audio_sample_rate);
    w.writeI32(info.audio_channels);
    w.writeI32(info.audio_sample_type);
    w.writeI64(info.num_audio_samples);
    w.writeU32(info.audio_channel_mask);
    w.writeBool(info.is_field_based);
    w.writeBool(info.is_tff);
    w.writeBool(info.is_bff);
}

bool readClipInfo(BinaryReader& r, avs::ClipInfo& out) {
    int pixel_type = 0;
    const bool ok = r.readI32(out.width) && r.readI32(out.height) && r.readU32(out.fps_num) &&
                    r.readU32(out.fps_den) && r.readI32(out.num_frames) && r.readI32(pixel_type) &&
                    r.readBool(out.has_video) && r.readBool(out.has_audio) &&
                    r.readI32(out.audio_sample_rate) && r.readI32(out.audio_channels) &&
                    r.readI32(out.audio_sample_type) && r.readI64(out.num_audio_samples) &&
                    r.readU32(out.audio_channel_mask) && r.readBool(out.is_field_based) &&
                    r.readBool(out.is_tff) && r.readBool(out.is_bff);
    if (!ok) return false;
    out.format = avs::describePixelFormat(pixel_type);
    return true;
}

void writeFunctionSignature(BinaryWriter& w, const avs::FunctionSignature& sig) {
    w.writeString(sig.name);
    w.writeString(sig.raw_params);
    w.writeU8(static_cast<std::uint8_t>(sig.source));
    w.writeString(sig.origin_file);
    w.writeU32(static_cast<std::uint32_t>(sig.params.size()));
    for (const auto& p : sig.params) {
        w.writeString(p.name);
        w.writeU8(static_cast<std::uint8_t>(p.type));
        w.writeU8(static_cast<std::uint8_t>(p.arity));
        w.writeBool(p.is_named);
        w.writeString(p.default_value);
    }
}

bool readFunctionSignature(BinaryReader& r, avs::FunctionSignature& out) {
    std::uint8_t src = 0;
    std::uint32_t param_count = 0;
    if (!r.readString(out.name) || !r.readString(out.raw_params) || !r.readU8(src) ||
        !r.readString(out.origin_file) || !r.readU32(param_count) || param_count > 4096) {
        return false;
    }
    out.source = static_cast<avs::FunctionSource>(src);
    out.params.resize(param_count);
    for (auto& p : out.params) {
        std::uint8_t pt = 0;
        std::uint8_t pa = 0;
        if (!r.readString(p.name) || !r.readU8(pt) || !r.readU8(pa) || !r.readBool(p.is_named) ||
            !r.readString(p.default_value)) {
            return false;
        }
        p.type = static_cast<avs::ParamType>(pt);
        p.arity = static_cast<avs::ParamArity>(pa);
    }
    return true;
}

void writeCompileOutcome(BinaryWriter& w, const CompileOutcome& outcome) {
    w.writeU64(outcome.revision);
    w.writeU8(static_cast<std::uint8_t>(outcome.value_kind));
    w.writeBool(outcome.clip_info.has_value());
    if (outcome.clip_info.has_value()) {
        writeClipInfo(w, *outcome.clip_info);
    }
    w.writeString(outcome.display_value);
    w.writeF64(outcome.compile_ms);
    w.writeU32(static_cast<std::uint32_t>(outcome.discovered_plugins.size()));
    for (const auto& sig : outcome.discovered_plugins) {
        writeFunctionSignature(w, sig);
    }
}

bool readCompileOutcome(BinaryReader& r, CompileOutcome& out) {
    std::uint8_t kind = 0;
    bool has_clip = false;
    if (!r.readU64(out.revision) || !r.readU8(kind) || !r.readBool(has_clip)) {
        return false;
    }
    out.value_kind = static_cast<avs::EvalValueKind>(kind);
    if (has_clip) {
        avs::ClipInfo ci;
        if (!readClipInfo(r, ci)) return false;
        out.clip_info = std::move(ci);
    } else {
        out.clip_info.reset();
    }
    std::uint32_t disc_count = 0;
    if (!r.readString(out.display_value) || !r.readF64(out.compile_ms) ||
        !r.readU32(disc_count) || disc_count > 65536) {
        return false;
    }
    out.discovered_plugins.resize(disc_count);
    for (auto& sig : out.discovered_plugins) {
        if (!readFunctionSignature(r, sig)) return false;
    }
    return true;
}

void writeFrameProperties(BinaryWriter& w, const avs::FrameProperties& props) {
    w.writeU32(static_cast<std::uint32_t>(props.entries.size()));
    for (const auto& [key, val] : props.entries) {
        w.writeString(key);
        w.writeU8(static_cast<std::uint8_t>(val.kind));
        w.writeI32(val.element_count);
        switch (val.kind) {
            case avs::FramePropertyValue::Kind::Int:
                w.writeU32(static_cast<std::uint32_t>(val.ints.size()));
                for (std::int64_t x : val.ints) w.writeI64(x);
                break;
            case avs::FramePropertyValue::Kind::Float:
                w.writeU32(static_cast<std::uint32_t>(val.floats.size()));
                for (double x : val.floats) w.writeF64(x);
                break;
            case avs::FramePropertyValue::Kind::Utf8String:
                w.writeU32(static_cast<std::uint32_t>(val.strings.size()));
                for (const auto& s : val.strings) w.writeString(s);
                break;
            case avs::FramePropertyValue::Kind::Binary:
                w.writeU32(static_cast<std::uint32_t>(val.binaries.size()));
                for (const auto& b : val.binaries) w.writeBytes(b);
                break;
            case avs::FramePropertyValue::Kind::Unset:
            case avs::FramePropertyValue::Kind::Clip:
            case avs::FramePropertyValue::Kind::Frame:
                break;
        }
    }
}

bool readFrameProperties(BinaryReader& r, avs::FrameProperties& out) {
    std::uint32_t count = 0;
    if (!r.readU32(count) || count > 65536) return false;
    out.entries.clear();
    out.entries.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string key;
        std::uint8_t kind = 0;
        avs::FramePropertyValue val;
        if (!r.readString(key) || !r.readU8(kind) || !r.readI32(val.element_count)) {
            return false;
        }
        val.kind = static_cast<avs::FramePropertyValue::Kind>(kind);
        std::uint32_t n = 0;
        switch (val.kind) {
            case avs::FramePropertyValue::Kind::Int:
                if (!r.readU32(n) || n > 65536) return false;
                val.ints.resize(n);
                for (auto& x : val.ints) {
                    if (!r.readI64(x)) return false;
                }
                break;
            case avs::FramePropertyValue::Kind::Float:
                if (!r.readU32(n) || n > 65536) return false;
                val.floats.resize(n);
                for (auto& x : val.floats) {
                    if (!r.readF64(x)) return false;
                }
                break;
            case avs::FramePropertyValue::Kind::Utf8String:
                if (!r.readU32(n) || n > 65536) return false;
                val.strings.resize(n);
                for (auto& s : val.strings) {
                    if (!r.readString(s)) return false;
                }
                break;
            case avs::FramePropertyValue::Kind::Binary:
                if (!r.readU32(n) || n > 65536) return false;
                val.binaries.resize(n);
                for (auto& b : val.binaries) {
                    if (!r.readBytes(b)) return false;
                }
                break;
            case avs::FramePropertyValue::Kind::Unset:
            case avs::FramePropertyValue::Kind::Clip:
            case avs::FramePropertyValue::Kind::Frame:
                break;
        }
        out.entries.emplace_back(std::move(key), std::move(val));
    }
    return true;
}

void writeDecodeFrameMeta(BinaryWriter& w, const DecodeFrameMeta& meta) {
    w.writeI32(meta.frame_number);
    w.writeU64(meta.revision);
    w.writeI32(meta.width);
    w.writeI32(meta.height);
    w.writeI32(meta.pixel_type);
    for (const auto& pl : meta.planes) {
        w.writeU64(pl.offset);
        w.writeI32(pl.pitch);
        w.writeI32(pl.row_bytes);
        w.writeI32(pl.width);
        w.writeI32(pl.height);
    }
    w.writeU32(meta.shm_epoch);
    w.writeU32(meta.slot_index);
    w.writeU64(meta.shm_slot_bytes);
    w.writeU64(meta.storage_bytes);
    writeFrameProperties(w, meta.properties);
}

bool readDecodeFrameMeta(BinaryReader& r, DecodeFrameMeta& out) {
    if (!r.readI32(out.frame_number) || !r.readU64(out.revision) || !r.readI32(out.width) ||
        !r.readI32(out.height) || !r.readI32(out.pixel_type)) {
        return false;
    }
    for (auto& pl : out.planes) {
        std::uint64_t off = 0;
        if (!r.readU64(off) || !r.readI32(pl.pitch) || !r.readI32(pl.row_bytes) ||
            !r.readI32(pl.width) || !r.readI32(pl.height)) {
            return false;
        }
        pl.offset = static_cast<std::size_t>(off);
    }
    return r.readU32(out.shm_epoch) && r.readU32(out.slot_index) &&
           r.readU64(out.shm_slot_bytes) && r.readU64(out.storage_bytes) &&
           readFrameProperties(r, out.properties);
}

}  // namespace avsprism::engine::ipc
