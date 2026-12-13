#pragma once

#include "avs/AvsPixelFormat.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace avsprism::avs {

struct FramePropertyValue {
    enum class Kind : std::uint8_t {
        Unset = 0,
        Int,
        Float,
        Utf8String,
        Binary,
        Clip,
        Frame,
    };

    Kind kind = Kind::Unset;
    std::vector<std::int64_t> ints;
    std::vector<double> floats;
    std::vector<std::string> strings;
    std::vector<std::vector<std::uint8_t>> binaries;
    int element_count = 0;

    [[nodiscard]] std::string formatDisplay() const;
};

struct FrameProperties {
    std::vector<std::pair<std::string, FramePropertyValue>> entries;

    void set(std::string key, FramePropertyValue value);
    [[nodiscard]] const FramePropertyValue* find(std::string_view key) const noexcept;

    [[nodiscard]] std::optional<std::int64_t> getInt(std::string_view key,
                                                     std::size_t index = 0) const noexcept;
    [[nodiscard]] std::optional<double> getFloat(std::string_view key,
                                                 std::size_t index = 0) const noexcept;
    [[nodiscard]] std::optional<std::string_view> getString(std::string_view key,
                                                            std::size_t index = 0) const noexcept;

    [[nodiscard]] std::optional<std::int64_t> matrix() const noexcept { return getInt("_Matrix"); }
    [[nodiscard]] std::optional<std::int64_t> colorRange() const noexcept {
        return getInt("_ColorRange");
    }
    [[nodiscard]] std::optional<std::int64_t> chromaLocation() const noexcept {
        return getInt("_ChromaLocation");
    }
    [[nodiscard]] std::optional<std::int64_t> transfer() const noexcept {
        return getInt("_Transfer");
    }
    [[nodiscard]] std::optional<std::int64_t> primaries() const noexcept {
        return getInt("_Primaries");
    }
    [[nodiscard]] std::optional<std::int64_t> fieldBased() const noexcept {
        return getInt("_FieldBased");
    }
    [[nodiscard]] std::optional<std::string_view> pictType() const noexcept {
        return getString("_PictType");
    }

    [[nodiscard]] std::size_t approximateBytes() const noexcept;
};

struct PlaneLayout {
    std::size_t offset = 0;
    int pitch = 0;
    int row_bytes = 0;
    int width = 0;
    int height = 0;
};

struct PixelSample {
    bool valid = false;
    bool is_float = false;
    std::uint8_t component_count = 0;
    std::array<std::uint32_t, 4> int_values = {0, 0, 0, 0};
    std::array<double, 4> float_values = {0.0, 0.0, 0.0, 0.0};
};

class FrameBuffer final {
public:
    static constexpr std::size_t kRowAlignment = 64;

    int frame_number = -1;
    std::uint64_t revision = 0;
    int width = 0;
    int height = 0;
    PixelFormatInfo format;
    std::array<PlaneLayout, 4> planes{};
    std::vector<std::uint8_t> storage;
    FrameProperties properties;

    [[nodiscard]] static std::shared_ptr<FrameBuffer> allocate(int frame_number, int width,
                                                               int height,
                                                               const PixelFormatInfo& format,
                                                               std::uint64_t revision = 0);

    [[nodiscard]] bool isValid() const noexcept {
        return format.isValid() && width > 0 && height > 0 && !storage.empty();
    }

    [[nodiscard]] std::span<const std::uint8_t> planeBytes(int plane_index) const noexcept;
    [[nodiscard]] std::span<std::uint8_t> mutablePlaneBytes(int plane_index) noexcept;
    [[nodiscard]] const std::uint8_t* planeRow(int plane_index, int y) const noexcept;
    [[nodiscard]] std::uint8_t* mutablePlaneRow(int plane_index, int y) noexcept;

    [[nodiscard]] std::size_t memoryBytes() const noexcept;
    [[nodiscard]] PixelSample samplePixel(int x, int y) const noexcept;
};

}  // namespace avsprism::avs
