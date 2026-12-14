#pragma once

#include "avs/AvsClip.h"
#include "avs/AvsError.h"
#include "avs/FrameBuffer.h"
#include "avs/PluginCatalog.h"
#include "engine/ISessionBackend.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace avsprism::engine::ipc {

inline constexpr std::uint32_t kFrameMagic = 0x5052534Du;  // 'PRSM'
inline constexpr std::uint16_t kProtocolVersion = 1;
inline constexpr std::size_t kMaxControlPayloadBytes = 64ULL * 1024ULL * 1024ULL;
inline constexpr std::uint32_t kShmSlotCount = 4;
inline constexpr std::size_t kShmSlotAlignment = 64;

enum class MsgType : std::uint16_t {
    Hello = 1,
    SetConfig = 2,
    CompileScript = 3,
    DecodeFrame = 4,
    ReadAudio = 5,
    DumpFilterGraph = 6,
    Reset = 7,
    Shutdown = 8,

    ResponseOk = 0x8001,
    ResponseError = 0x8002,
};

struct FrameHeader {
    std::uint32_t magic = kFrameMagic;
    std::uint16_t type = 0;
    std::uint16_t version = kProtocolVersion;
    std::uint32_t payload_bytes = 0;
    std::uint32_t reserved = 0;
};
static_assert(sizeof(FrameHeader) == 16);

// Safe little-endian binary serializer / deserializer for control & metadata payloads.
class BinaryWriter final {
public:
    void reserve(std::size_t bytes) { buf_.reserve(bytes); }

    void writeU8(std::uint8_t v);
    void writeU16(std::uint16_t v);
    void writeU32(std::uint32_t v);
    void writeI32(std::int32_t v);
    void writeU64(std::uint64_t v);
    void writeI64(std::int64_t v);
    void writeF64(double v);
    void writeBool(bool v) { writeU8(v ? 1u : 0u); }
    void writeString(std::string_view s);
    void writeBytes(std::span<const std::uint8_t> bytes);

    [[nodiscard]] const std::vector<std::uint8_t>& data() const noexcept { return buf_; }
    [[nodiscard]] std::vector<std::uint8_t> take() noexcept { return std::move(buf_); }

private:
    std::vector<std::uint8_t> buf_;
};

class BinaryReader final {
public:
    explicit BinaryReader(std::span<const std::uint8_t> data) noexcept : data_(data) {}

    [[nodiscard]] bool readU8(std::uint8_t& out) noexcept;
    [[nodiscard]] bool readU16(std::uint16_t& out) noexcept;
    [[nodiscard]] bool readU32(std::uint32_t& out) noexcept;
    [[nodiscard]] bool readI32(std::int32_t& out) noexcept;
    [[nodiscard]] bool readU64(std::uint64_t& out) noexcept;
    [[nodiscard]] bool readI64(std::int64_t& out) noexcept;
    [[nodiscard]] bool readF64(double& out) noexcept;
    [[nodiscard]] bool readBool(bool& out) noexcept;
    [[nodiscard]] bool readString(std::string& out, std::size_t max_len = kMaxControlPayloadBytes);
    [[nodiscard]] bool readBytes(std::vector<std::uint8_t>& out,
                                 std::size_t max_len = kMaxControlPayloadBytes);

    [[nodiscard]] std::size_t remaining() const noexcept { return data_.size() - pos_; }

private:
    std::span<const std::uint8_t> data_;
    std::size_t pos_ = 0;
};

// Domain struct codecs
void writeScriptError(BinaryWriter& w, const avs::ScriptError& err);
[[nodiscard]] bool readScriptError(BinaryReader& r, avs::ScriptError& out);

void writeClipInfo(BinaryWriter& w, const avs::ClipInfo& info);
[[nodiscard]] bool readClipInfo(BinaryReader& r, avs::ClipInfo& out);

void writeFunctionSignature(BinaryWriter& w, const avs::FunctionSignature& sig);
[[nodiscard]] bool readFunctionSignature(BinaryReader& r, avs::FunctionSignature& out);

void writeCompileOutcome(BinaryWriter& w, const CompileOutcome& outcome);
[[nodiscard]] bool readCompileOutcome(BinaryReader& r, CompileOutcome& out);

void writeFrameProperties(BinaryWriter& w, const avs::FrameProperties& props);
[[nodiscard]] bool readFrameProperties(BinaryReader& r, avs::FrameProperties& out);

struct DecodeFrameMeta {
    int frame_number = -1;
    std::uint64_t revision = 0;
    int width = 0;
    int height = 0;
    int pixel_type = 0;
    std::array<avs::PlaneLayout, 4> planes{};
    std::uint32_t shm_epoch = 0;
    std::uint32_t slot_index = 0;
    std::uint64_t shm_slot_bytes = 0;
    std::uint64_t storage_bytes = 0;
    avs::FrameProperties properties;
};

void writeDecodeFrameMeta(BinaryWriter& w, const DecodeFrameMeta& meta);
[[nodiscard]] bool readDecodeFrameMeta(BinaryReader& r, DecodeFrameMeta& out);

#ifdef _WIN32
struct PipeIoError {
    DWORD win32_error = 0;
    std::string message;
};

[[nodiscard]] std::expected<void, PipeIoError> sendPipeMessage(
    HANDLE pipe, MsgType type, std::span<const std::uint8_t> payload);

[[nodiscard]] std::expected<std::pair<MsgType, std::vector<std::uint8_t>>, PipeIoError>
recvPipeMessage(HANDLE pipe);

// Win32 CreateFileMappingW shared-memory ring for bulk planar frames and PCM audio slabs.
class SharedMemoryRing final {
public:
    SharedMemoryRing() = default;
    ~SharedMemoryRing();

    SharedMemoryRing(const SharedMemoryRing&) = delete;
    SharedMemoryRing& operator=(const SharedMemoryRing&) = delete;

    // Producer side (AvsPrismWorker.exe): creates or grows ring mapping to hold >= min_slot_bytes.
    [[nodiscard]] std::expected<void, std::string> ensureProducerCapacity(
        const std::wstring& name_prefix, std::size_t min_slot_bytes);

    // Consumer side (AvsPrism.exe): opens the named mapping for a specific epoch & slot size.
    [[nodiscard]] std::expected<void, std::string> openConsumerEpoch(
        const std::wstring& name_prefix, std::uint32_t epoch, std::size_t slot_bytes);

    void close() noexcept;

    [[nodiscard]] std::uint32_t epoch() const noexcept { return epoch_; }
    [[nodiscard]] std::size_t slotBytes() const noexcept { return slot_bytes_; }
    [[nodiscard]] std::uint32_t nextSlotIndex() noexcept {
        const std::uint32_t idx = cursor_ % kShmSlotCount;
        ++cursor_;
        return idx;
    }

    [[nodiscard]] std::uint8_t* mutableSlot(std::uint32_t slot_index) noexcept;
    [[nodiscard]] const std::uint8_t* slot(std::uint32_t slot_index) const noexcept;

    [[nodiscard]] static std::wstring mappingName(const std::wstring& prefix,
                                                  std::uint32_t epoch);

private:
    HANDLE mapping_ = nullptr;
    std::uint8_t* view_ = nullptr;
    std::size_t total_bytes_ = 0;
    std::size_t slot_bytes_ = 0;
    std::uint32_t epoch_ = 0;
    std::uint32_t cursor_ = 0;
    std::wstring current_prefix_;
};
#endif

}  // namespace avsprism::engine::ipc
