#pragma once

#include "avs/FrameBuffer.h"
#include "render/Colorimetry.h"
#include "render/D3D11Device.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace avsprism::render {

enum class ImageExportFormat : std::uint8_t {
    AutoFromExtension = 0,
    Png,
    Bmp,
    Tiff,
    Jpeg,
};

struct ExportedRgba8 {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba8;
};

[[nodiscard]] ImageExportFormat detectExportFormat(const std::filesystem::path& path) noexcept;

// Encodes an RGBA8 buffer to PNG, BMP, TIFF, or JPEG using native Windows Imaging Component (WIC).
[[nodiscard]] std::expected<void, std::string> exportRgba8ToFile(
    std::span<const std::uint8_t> rgba8, int width, int height,
    const std::filesystem::path& output_path,
    ImageExportFormat format = ImageExportFormat::AutoFromExtension);

// Renders any AviSynth+ 3.7.6 FrameBuffer through the D3D11 colorimetry/HDR pipeline to RGBA8.
[[nodiscard]] std::expected<ExportedRgba8, std::string> renderFrameToRgba8(
    std::shared_ptr<D3D11Device> device, const avs::FrameBuffer& frame,
    const ColorimetryOverrides& overrides = {});

// Renders and encodes any AviSynth+ FrameBuffer directly to an image file on disk.
[[nodiscard]] std::expected<void, std::string> exportFrameToFile(
    std::shared_ptr<D3D11Device> device, const avs::FrameBuffer& frame,
    const std::filesystem::path& output_path, const ColorimetryOverrides& overrides = {},
    ImageExportFormat format = ImageExportFormat::AutoFromExtension);

}  // namespace avsprism::render
