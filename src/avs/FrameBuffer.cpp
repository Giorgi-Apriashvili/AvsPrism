#include "avs/FrameBuffer.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace avsprism::avs {

namespace {

constexpr std::size_t alignUp(std::size_t value, std::size_t alignment) noexcept {
    return (value + alignment - 1) & ~(alignment - 1);
}

std::uint16_t readU16(const std::uint8_t* p) noexcept {
    std::uint16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

float readF32(const std::uint8_t* p) noexcept {
    float v = 0.0f;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

}  // namespace

std::string FramePropertyValue::formatDisplay() const {
    switch (kind) {
        case Kind::Unset: return "<unset>";
        case Kind::Int: {
            if (ints.empty()) {
                return "[]";
            }
            if (ints.size() == 1) {
                return std::to_string(ints[0]);
            }
            std::string out = "[";
            for (std::size_t i = 0; i < ints.size(); ++i) {
                if (i > 0) {
                    out += ", ";
                }
                out += std::to_string(ints[i]);
            }
            out += "]";
            return out;
        }
        case Kind::Float: {
            if (floats.empty()) {
                return "[]";
            }
            if (floats.size() == 1) {
                return std::format("{:.6g}", floats[0]);
            }
            std::string out = "[";
            for (std::size_t i = 0; i < floats.size(); ++i) {
                if (i > 0) {
                    out += ", ";
                }
                out += std::format("{:.6g}", floats[i]);
            }
            out += "]";
            return out;
        }
        case Kind::Utf8String: {
            if (strings.empty()) {
                return "";
            }
            if (strings.size() == 1) {
                return strings[0];
            }
            std::string out = "[";
            for (std::size_t i = 0; i < strings.size(); ++i) {
                if (i > 0) {
                    out += ", ";
                }
                out += '"' + strings[i] + '"';
            }
            out += "]";
            return out;
        }
        case Kind::Binary: {
            if (binaries.size() == 1) {
                return std::format("<binary {} bytes>", binaries[0].size());
            }
            return std::format("<{} binary blobs>", binaries.size());
        }
        case Kind::Clip: return std::format("<clip x{}>", element_count);
        case Kind::Frame: return std::format("<frame x{}>", element_count);
    }
    return "<unknown>";
}

void FrameProperties::set(std::string key, FramePropertyValue value) {
    auto it = std::lower_bound(entries.begin(), entries.end(), key,
                               [](const auto& entry, const std::string& k) {
                                   return entry.first < k;
                               });
    if (it != entries.end() && it->first == key) {
        it->second = std::move(value);
    } else {
        entries.emplace(it, std::move(key), std::move(value));
    }
}

const FramePropertyValue* FrameProperties::find(std::string_view key) const noexcept {
    const auto it = std::lower_bound(
        entries.begin(), entries.end(), key,
        [](const auto& entry, std::string_view k) { return entry.first < k; });
    if (it != entries.end() && it->first == key) {
        return &it->second;
    }
    return nullptr;
}

std::optional<std::int64_t> FrameProperties::getInt(std::string_view key,
                                                    std::size_t index) const noexcept {
    const auto* prop = find(key);
    if (prop == nullptr || prop->kind != FramePropertyValue::Kind::Int ||
        index >= prop->ints.size()) {
        return std::nullopt;
    }
    return prop->ints[index];
}

std::optional<double> FrameProperties::getFloat(std::string_view key,
                                                std::size_t index) const noexcept {
    const auto* prop = find(key);
    if (prop == nullptr || prop->kind != FramePropertyValue::Kind::Float ||
        index >= prop->floats.size()) {
        return std::nullopt;
    }
    return prop->floats[index];
}

std::optional<std::string_view> FrameProperties::getString(std::string_view key,
                                                           std::size_t index) const noexcept {
    const auto* prop = find(key);
    if (prop == nullptr || prop->kind != FramePropertyValue::Kind::Utf8String ||
        index >= prop->strings.size()) {
        return std::nullopt;
    }
    return std::string_view(prop->strings[index]);
}

std::size_t FrameProperties::approximateBytes() const noexcept {
    std::size_t total = entries.capacity() * sizeof(entries[0]);
    for (const auto& [k, v] : entries) {
        total += k.size();
        total += v.ints.size() * sizeof(std::int64_t);
        total += v.floats.size() * sizeof(double);
        for (const auto& s : v.strings) {
            total += s.size();
        }
        for (const auto& b : v.binaries) {
            total += b.size();
        }
    }
    return total;
}

std::shared_ptr<FrameBuffer> FrameBuffer::allocate(int frame_number, int width, int height,
                                                   const PixelFormatInfo& format,
                                                   std::uint64_t revision) {
    if (!format.isValid() || width <= 0 || height <= 0) {
        return nullptr;
    }

    auto buf = std::make_shared<FrameBuffer>();
    buf->frame_number = frame_number;
    buf->revision = revision;
    buf->width = width;
    buf->height = height;
    buf->format = format;

    std::size_t total_size = 0;
    for (int p = 0; p < static_cast<int>(format.num_planes); ++p) {
        const int pw = format.planeWidth(p, width);
        const int ph = format.planeHeight(p, height);
        const int rb = format.planeRowBytes(p, width);
        if (pw <= 0 || ph <= 0 || rb <= 0) {
            return nullptr;
        }
        const std::size_t pitch = alignUp(static_cast<std::size_t>(rb), kRowAlignment);
        const std::size_t offset = alignUp(total_size, kRowAlignment);
        buf->planes[static_cast<std::size_t>(p)] = PlaneLayout{
            .offset = offset,
            .pitch = static_cast<int>(pitch),
            .row_bytes = rb,
            .width = pw,
            .height = ph,
        };
        total_size = offset + pitch * static_cast<std::size_t>(ph);
    }

    buf->storage.resize(total_size);
    return buf;
}

std::span<const std::uint8_t> FrameBuffer::planeBytes(int plane_index) const noexcept {
    if (plane_index < 0 || plane_index >= static_cast<int>(format.num_planes)) {
        return {};
    }
    const auto& pl = planes[static_cast<std::size_t>(plane_index)];
    const std::size_t byte_count =
        static_cast<std::size_t>(pl.pitch) * static_cast<std::size_t>(pl.height);
    if (pl.offset + byte_count > storage.size()) {
        return {};
    }
    return std::span<const std::uint8_t>(storage.data() + pl.offset, byte_count);
}

std::span<std::uint8_t> FrameBuffer::mutablePlaneBytes(int plane_index) noexcept {
    if (plane_index < 0 || plane_index >= static_cast<int>(format.num_planes)) {
        return {};
    }
    const auto& pl = planes[static_cast<std::size_t>(plane_index)];
    const std::size_t byte_count =
        static_cast<std::size_t>(pl.pitch) * static_cast<std::size_t>(pl.height);
    if (pl.offset + byte_count > storage.size()) {
        return {};
    }
    return std::span<std::uint8_t>(storage.data() + pl.offset, byte_count);
}

const std::uint8_t* FrameBuffer::planeRow(int plane_index, int y) const noexcept {
    if (plane_index < 0 || plane_index >= static_cast<int>(format.num_planes)) {
        return nullptr;
    }
    const auto& pl = planes[static_cast<std::size_t>(plane_index)];
    if (y < 0 || y >= pl.height) {
        return nullptr;
    }
    return storage.data() + pl.offset +
           static_cast<std::size_t>(y) * static_cast<std::size_t>(pl.pitch);
}

std::uint8_t* FrameBuffer::mutablePlaneRow(int plane_index, int y) noexcept {
    if (plane_index < 0 || plane_index >= static_cast<int>(format.num_planes)) {
        return nullptr;
    }
    const auto& pl = planes[static_cast<std::size_t>(plane_index)];
    if (y < 0 || y >= pl.height) {
        return nullptr;
    }
    return storage.data() + pl.offset +
           static_cast<std::size_t>(y) * static_cast<std::size_t>(pl.pitch);
}

std::size_t FrameBuffer::memoryBytes() const noexcept {
    return sizeof(FrameBuffer) + storage.capacity() + properties.approximateBytes();
}

PixelSample FrameBuffer::samplePixel(int x, int y) const noexcept {
    PixelSample out;
    if (!isValid() || x < 0 || x >= width || y < 0 || y >= height) {
        return out;
    }

    out.valid = true;
    out.is_float = format.isFloat();
    out.component_count = format.num_components;

    if (format.is_planar) {
        for (int p = 0; p < static_cast<int>(format.num_planes); ++p) {
            int px = x;
            int py = y;
            if (format.family == ColorFamily::Yuv && (p == 1 || p == 2)) {
                px >>= format.subsampling_w_log2;
                py >>= format.subsampling_h_log2;
            }
            const std::uint8_t* row = planeRow(p, py);
            if (row == nullptr) {
                return {};
            }
            const auto idx = static_cast<std::size_t>(p);
            if (format.bytes_per_component == 1) {
                out.int_values[idx] = row[px];
                out.float_values[idx] = static_cast<double>(row[px]) / 255.0;
            } else if (format.bytes_per_component == 2) {
                const std::uint16_t v = readU16(row + static_cast<std::size_t>(px) * 2);
                const double max_v = static_cast<double>((1u << format.bits_per_component) - 1u);
                out.int_values[idx] = v;
                out.float_values[idx] = static_cast<double>(v) / max_v;
            } else if (format.bytes_per_component == 4) {
                out.float_values[idx] = readF32(row + static_cast<std::size_t>(px) * 4);
            }
        }
        return out;
    }

    // Packed formats
    const int src_y = format.is_bottom_up ? (height - 1 - y) : y;
    const std::uint8_t* row = planeRow(0, src_y);
    if (row == nullptr) {
        return {};
    }

    if (format.is_yuy2) {
        const int pair_x = (x & ~1) * 2;
        const std::uint8_t yv = row[pair_x + ((x & 1) ? 2 : 0)];
        const std::uint8_t uv = row[pair_x + 1];
        const std::uint8_t vv = row[pair_x + 3];
        out.int_values = {yv, uv, vv, 0};
        out.float_values = {yv / 255.0, uv / 255.0, vv / 255.0, 0.0};
        return out;
    }

    // Packed BGR24 / BGR32 / BGR48 / BGR64 -> report logical R, G, B [, A]
    if (format.bytes_per_component == 1) {
        const std::uint8_t* px = row + static_cast<std::size_t>(x) * format.num_components;
        out.int_values[0] = px[2];  // R
        out.int_values[1] = px[1];  // G
        out.int_values[2] = px[0];  // B
        if (format.has_alpha) {
            out.int_values[3] = px[3];
        }
        for (std::size_t c = 0; c < format.num_components; ++c) {
            out.float_values[c] = static_cast<double>(out.int_values[c]) / 255.0;
        }
        return out;
    }
    if (format.bytes_per_component == 2) {
        const std::uint8_t* px = row + static_cast<std::size_t>(x) * format.num_components * 2;
        out.int_values[0] = readU16(px + 4);  // R
        out.int_values[1] = readU16(px + 2);  // G
        out.int_values[2] = readU16(px + 0);  // B
        if (format.has_alpha) {
            out.int_values[3] = readU16(px + 6);
        }
        for (std::size_t c = 0; c < format.num_components; ++c) {
            out.float_values[c] = static_cast<double>(out.int_values[c]) / 65535.0;
        }
        return out;
    }

    return {};
}

}  // namespace avsprism::avs
