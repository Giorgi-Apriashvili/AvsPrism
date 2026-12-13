#pragma once

#include "avs/FrameBuffer.h"
#include "render/Colorimetry.h"
#include "render/D3D11Device.h"

#include <array>
#include <expected>
#include <string>

namespace avsprism::render {

struct PlaneGpuTexture {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    int width = 0;
    int height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

struct UploadedFrameSlot {
    std::array<PlaneGpuTexture, 4> planes;
    bool valid = false;
    int width = 0;
    int height = 0;
    FrameShaderParams base_params;
};

[[nodiscard]] DXGI_FORMAT planeDxgiFormat(const avs::PixelFormatInfo& fmt) noexcept;

[[nodiscard]] std::expected<void, std::string> uploadFrameToGpuSlot(
    const D3D11Device& device, const avs::FrameBuffer& frame, const ColorimetryOverrides& overrides,
    bool output_hdr10, UploadedFrameSlot& slot);

}  // namespace avsprism::render
