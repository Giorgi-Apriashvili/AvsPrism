#include "render/FrameExport.h"
#include "render/D3D11VideoRenderer.h"

#include <algorithm>
#include <cctype>
#include <vector>

#ifdef _WIN32
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace avsprism::render {

ImageExportFormat detectExportFormat(const std::filesystem::path& path) noexcept {
    std::string ext = path.extension().string();
    for (char& ch : ext) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (ext == ".bmp") {
        return ImageExportFormat::Bmp;
    }
    if (ext == ".tif" || ext == ".tiff") {
        return ImageExportFormat::Tiff;
    }
    if (ext == ".jpg" || ext == ".jpeg") {
        return ImageExportFormat::Jpeg;
    }
    return ImageExportFormat::Png;
}

std::expected<void, std::string> exportRgba8ToFile(std::span<const std::uint8_t> rgba8, int width,
                                                   int height,
                                                   const std::filesystem::path& output_path,
                                                   ImageExportFormat format) {
    if (width <= 0 || height <= 0) {
        return std::unexpected("Invalid image dimensions for export");
    }
    const std::size_t expected_bytes =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U;
    if (rgba8.size() < expected_bytes) {
        return std::unexpected("RGBA8 buffer smaller than width*height*4");
    }

#ifdef _WIN32
    const ImageExportFormat resolved =
        (format == ImageExportFormat::AutoFromExtension) ? detectExportFormat(output_path) : format;

    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool did_co_init = SUCCEEDED(co_hr);

    struct ComGuard {
        bool active = false;
        ~ComGuard() {
            if (active) {
                CoUninitialize();
            }
        }
    } guard{did_co_init};

    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory)))) {
        return std::unexpected("Failed to create Windows Imaging Component (WIC) factory");
    }

    GUID container = GUID_ContainerFormatPng;
    bool drop_alpha = false;
    switch (resolved) {
        case ImageExportFormat::Bmp:
            container = GUID_ContainerFormatBmp;
            drop_alpha = true;
            break;
        case ImageExportFormat::Tiff:
            container = GUID_ContainerFormatTiff;
            break;
        case ImageExportFormat::Jpeg:
            container = GUID_ContainerFormatJpeg;
            drop_alpha = true;
            break;
        case ImageExportFormat::Png:
        case ImageExportFormat::AutoFromExtension:
        default:
            container = GUID_ContainerFormatPng;
            break;
    }

    Microsoft::WRL::ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(&stream))) {
        return std::unexpected("WIC CreateStream failed");
    }
    const std::wstring wpath = output_path.wstring();
    if (FAILED(stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE))) {
        return std::unexpected("Could not open output file for writing");
    }

    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(container, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) {
        return std::unexpected("WIC CreateEncoder/Initialize failed");
    }

    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame_enc;
    Microsoft::WRL::ComPtr<IPropertyBag2> props;
    if (FAILED(encoder->CreateNewFrame(&frame_enc, &props)) ||
        FAILED(frame_enc->Initialize(props.Get()))) {
        return std::unexpected("WIC CreateNewFrame failed");
    }
    if (FAILED(frame_enc->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)))) {
        return std::unexpected("WIC SetSize failed");
    }

    WICPixelFormatGUID dst_fmt =
        drop_alpha ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame_enc->SetPixelFormat(&dst_fmt))) {
        return std::unexpected("WIC SetPixelFormat failed");
    }

    const std::size_t pixel_count =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (drop_alpha) {
        std::vector<std::uint8_t> bgr(pixel_count * 3U);
        for (std::size_t i = 0; i < pixel_count; ++i) {
            bgr[i * 3U + 0U] = rgba8[i * 4U + 2U];
            bgr[i * 3U + 1U] = rgba8[i * 4U + 1U];
            bgr[i * 3U + 2U] = rgba8[i * 4U + 0U];
        }
        const UINT stride = static_cast<UINT>(width * 3);
        if (FAILED(frame_enc->WritePixels(static_cast<UINT>(height), stride,
                                          static_cast<UINT>(bgr.size()), bgr.data()))) {
            return std::unexpected("WIC WritePixels (BGR24) failed");
        }
    } else {
        std::vector<std::uint8_t> bgra(pixel_count * 4U);
        for (std::size_t i = 0; i < pixel_count; ++i) {
            bgra[i * 4U + 0U] = rgba8[i * 4U + 2U];
            bgra[i * 4U + 1U] = rgba8[i * 4U + 1U];
            bgra[i * 4U + 2U] = rgba8[i * 4U + 0U];
            bgra[i * 4U + 3U] = rgba8[i * 4U + 3U];
        }
        const UINT stride = static_cast<UINT>(width * 4);
        if (FAILED(frame_enc->WritePixels(static_cast<UINT>(height), stride,
                                          static_cast<UINT>(bgra.size()), bgra.data()))) {
            return std::unexpected("WIC WritePixels (BGRA32) failed");
        }
    }

    if (FAILED(frame_enc->Commit()) || FAILED(encoder->Commit())) {
        return std::unexpected("WIC Commit failed");
    }
    return {};
#else
    (void)output_path;
    (void)format;
    return std::unexpected("WIC export requires Windows");
#endif
}

std::expected<ExportedRgba8, std::string> renderFrameToRgba8(
    std::shared_ptr<D3D11Device> device, const avs::FrameBuffer& frame,
    const ColorimetryOverrides& overrides) {
    if (!device) {
        return std::unexpected("D3D11Device is null");
    }
    D3D11VideoRenderer renderer(std::move(device));
    if (auto r = renderer.initializePipeline(); !r.has_value()) {
        return std::unexpected(r.error());
    }
    ViewportState vs;
    vs.fit_to_window = true;
    vs.show_pixel_grid = false;
    vs.colorimetry = overrides;
    renderer.setViewportState(vs);

    if (auto u = renderer.uploadPrimaryFrame(frame); !u.has_value()) {
        return std::unexpected(u.error());
    }
    auto px = renderer.renderOffscreenRgba8(frame.width, frame.height);
    if (!px.has_value()) {
        return std::unexpected(px.error());
    }
    return ExportedRgba8{frame.width, frame.height, std::move(*px)};
}

std::expected<void, std::string> exportFrameToFile(std::shared_ptr<D3D11Device> device,
                                                   const avs::FrameBuffer& frame,
                                                   const std::filesystem::path& output_path,
                                                   const ColorimetryOverrides& overrides,
                                                   ImageExportFormat format) {
    auto rendered = renderFrameToRgba8(std::move(device), frame, overrides);
    if (!rendered.has_value()) {
        return std::unexpected(rendered.error());
    }
    return exportRgba8ToFile(rendered->rgba8, rendered->width, rendered->height, output_path,
                             format);
}

}  // namespace avsprism::render
