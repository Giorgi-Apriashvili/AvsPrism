#include "render/PlaneTextureUploader.h"

#include <cstring>
#include <format>

namespace avsprism::render {

namespace {

std::expected<void, std::string> ensurePlaneTexture(ID3D11Device* dev, PlaneGpuTexture& tex,
                                                    int width, int height, DXGI_FORMAT fmt) {
    if (tex.texture && tex.width == width && tex.height == height && tex.format == fmt) {
        return {};
    }
    tex.srv.Reset();
    tex.texture.Reset();

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = fmt;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    if (FAILED(dev->CreateTexture2D(&desc, nullptr, &tex.texture))) {
        return std::unexpected(std::format("CreateTexture2D({}x{}) failed", width, height));
    }
    if (FAILED(dev->CreateShaderResourceView(tex.texture.Get(), nullptr, &tex.srv))) {
        return std::unexpected("CreateShaderResourceView failed");
    }
    tex.width = width;
    tex.height = height;
    tex.format = fmt;
    return {};
}

}  // namespace

DXGI_FORMAT planeDxgiFormat(const avs::PixelFormatInfo& fmt) noexcept {
    if (fmt.is_yuy2) {
        return DXGI_FORMAT_R8G8_UNORM;
    }
    if (fmt.is_packed) {
        return (fmt.bytes_per_component == 2) ? DXGI_FORMAT_R16G16B16A16_UNORM
                                              : DXGI_FORMAT_B8G8R8A8_UNORM;
    }
    if (fmt.isFloat()) {
        return DXGI_FORMAT_R32_FLOAT;
    }
    if (fmt.bytes_per_component == 2) {
        return DXGI_FORMAT_R16_UNORM;
    }
    return DXGI_FORMAT_R8_UNORM;
}

std::expected<void, std::string> uploadFrameToGpuSlot(const D3D11Device& device,
                                                      const avs::FrameBuffer& frame,
                                                      const ColorimetryOverrides& overrides,
                                                      bool output_hdr10, UploadedFrameSlot& slot) {
    if (!frame.isValid()) {
        return std::unexpected("Cannot upload invalid FrameBuffer");
    }
    auto* dev = device.device();
    auto* ctx = device.context();
    if (dev == nullptr || ctx == nullptr) {
        return std::unexpected("Null D3D11 device/context");
    }

    const auto& fmt = frame.format;
    const DXGI_FORMAT dxgi_fmt = planeDxgiFormat(fmt);

    for (int p = 0; p < static_cast<int>(fmt.num_planes); ++p) {
        const auto& layout = frame.planes[static_cast<std::size_t>(p)];
        auto& gpu_tex = slot.planes[static_cast<std::size_t>(p)];
        if (auto ok = ensurePlaneTexture(dev, gpu_tex, layout.width, layout.height, dxgi_fmt);
            !ok.has_value()) {
            return ok;
        }

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(ctx->Map(gpu_tex.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            return std::unexpected("ID3D11DeviceContext::Map failed during plane upload");
        }

        auto* dst_base = static_cast<std::uint8_t*>(mapped.pData);
        const int dst_pitch = static_cast<int>(mapped.RowPitch);

        if (fmt.is_packed && !fmt.is_yuy2 && fmt.bytes_per_component == 1 &&
            fmt.num_components == 3) {
            for (int y = 0; y < layout.height; ++y) {
                const std::uint8_t* src = frame.planeRow(0, y);
                std::uint8_t* dst = dst_base + static_cast<std::size_t>(y) * dst_pitch;
                for (int x = 0; x < layout.width; ++x) {
                    dst[x * 4 + 0] = src[x * 3 + 0];
                    dst[x * 4 + 1] = src[x * 3 + 1];
                    dst[x * 4 + 2] = src[x * 3 + 2];
                    dst[x * 4 + 3] = 255;
                }
            }
        } else if (fmt.is_packed && !fmt.is_yuy2 && fmt.bytes_per_component == 2) {
            for (int y = 0; y < layout.height; ++y) {
                const auto* src = reinterpret_cast<const std::uint16_t*>(frame.planeRow(0, y));
                auto* dst = reinterpret_cast<std::uint16_t*>(dst_base +
                                                             static_cast<std::size_t>(y) * dst_pitch);
                const int stride_c = fmt.num_components;
                for (int x = 0; x < layout.width; ++x) {
                    dst[x * 4 + 0] = src[x * stride_c + 2];
                    dst[x * 4 + 1] = src[x * stride_c + 1];
                    dst[x * 4 + 2] = src[x * stride_c + 0];
                    dst[x * 4 + 3] = (stride_c == 4) ? src[x * stride_c + 3] : 65535;
                }
            }
        } else {
            for (int y = 0; y < layout.height; ++y) {
                std::memcpy(dst_base + static_cast<std::size_t>(y) * dst_pitch,
                            frame.planeRow(p, y), static_cast<std::size_t>(layout.row_bytes));
            }
        }

        ctx->Unmap(gpu_tex.texture.Get(), 0);
    }

    slot.valid = true;
    slot.width = frame.width;
    slot.height = frame.height;

    ColorimetryOverrides ov = overrides;
    ov.output_hdr10 = output_hdr10;
    slot.base_params = buildFrameShaderParams(frame, ov);
    return {};
}

}  // namespace avsprism::render
