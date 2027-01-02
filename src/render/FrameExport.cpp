#include "render/FrameExport.h"
#include "render/D3D11VideoRenderer.h"

#include <algorithm>
#include <cctype>
#include <vector>

#ifdef _WIN32
#include <objbase.h>
#include <wincodec.h>
#include <windows.h>
#include <wrl/client.h>
#endif

namespace avsprism::render {

namespace {

#ifdef _WIN32
struct ComInitGuard {
    bool active = false;
    ComInitGuard() noexcept {
        active = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    }
    ~ComInitGuard() {
        if (active) {
            CoUninitialize();
        }
    }
};

GUID containerGuidFor(ImageExportFormat fmt) noexcept {
    switch (fmt) {
        case ImageExportFormat::Bmp: return GUID_ContainerFormatBmp;
        case ImageExportFormat::Tiff: return GUID_ContainerFormatTiff;
        case ImageExportFormat::Jpeg: return GUID_ContainerFormatJpeg;
        case ImageExportFormat::Png:
        case ImageExportFormat::AutoFromExtension:
        default: return GUID_ContainerFormatPng;
    }
}

std::expected<void, std::string> writeWicFrame(const std::filesystem::path& output_path,
                                               ImageExportFormat resolved, int width, int height,
                                               WICPixelFormatGUID desired_fmt, UINT stride,
                                               std::span<std::uint8_t> pixels) {
    ComInitGuard com_guard;

    std::filesystem::path tmp_path = output_path;
    tmp_path += L".part";
    struct TempFileGuard {
        const std::filesystem::path* path = nullptr;
        bool keep = false;
        ~TempFileGuard() {
            if (!keep && path != nullptr) {
                std::error_code ec;
                std::filesystem::remove(*path, ec);
            }
        }
    } tmp_guard{&tmp_path, false};

    {
        Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&factory)))) {
            return std::unexpected("Failed to create Windows Imaging Component (WIC) factory");
        }

        Microsoft::WRL::ComPtr<IWICStream> stream;
        if (FAILED(factory->CreateStream(&stream))) {
            return std::unexpected("WIC CreateStream failed");
        }
        const std::wstring tmp_wpath = tmp_path.wstring();
        if (FAILED(stream->InitializeFromFilename(tmp_wpath.c_str(), GENERIC_WRITE))) {
            return std::unexpected("Could not open output file for writing");
        }

        Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
        if (FAILED(factory->CreateEncoder(containerGuidFor(resolved), nullptr, &encoder)) ||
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

        WICPixelFormatGUID actual_fmt = desired_fmt;
        if (FAILED(frame_enc->SetPixelFormat(&actual_fmt)) ||
            !IsEqualGUID(actual_fmt, desired_fmt)) {
            return std::unexpected("WIC encoder rejected requested pixel format");
        }

        if (FAILED(frame_enc->WritePixels(static_cast<UINT>(height), stride,
                                          static_cast<UINT>(pixels.size()), pixels.data()))) {
            return std::unexpected("WIC WritePixels failed");
        }
        if (FAILED(frame_enc->Commit()) || FAILED(encoder->Commit())) {
            return std::unexpected("WIC Commit failed");
        }
    }

    if (!MoveFileExW(tmp_path.c_str(), output_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        return std::unexpected("Could not finalize output image file");
    }
    tmp_guard.keep = true;
    return {};
}
#endif

}  // namespace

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
    const std::size_t pixel_count =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (rgba8.size() < pixel_count * 4U) {
        return std::unexpected("RGBA8 buffer smaller than width*height*4");
    }

#ifdef _WIN32
    const ImageExportFormat resolved =
        (format == ImageExportFormat::AutoFromExtension) ? detectExportFormat(output_path) : format;
    bool drop_alpha = (resolved == ImageExportFormat::Bmp || resolved == ImageExportFormat::Jpeg);
    if (!drop_alpha) {
        drop_alpha = true;
        for (std::size_t i = 0; i < pixel_count; ++i) {
            if (rgba8[i * 4U + 3U] != 255U) {
                drop_alpha = false;
                break;
            }
        }
    }

    if (drop_alpha) {
        std::vector<std::uint8_t> bgr(pixel_count * 3U);
        for (std::size_t i = 0; i < pixel_count; ++i) {
            bgr[i * 3U + 0U] = rgba8[i * 4U + 2U];
            bgr[i * 3U + 1U] = rgba8[i * 4U + 1U];
            bgr[i * 3U + 2U] = rgba8[i * 4U + 0U];
        }
        return writeWicFrame(output_path, resolved, width, height, GUID_WICPixelFormat24bppBGR,
                             static_cast<UINT>(width * 3), bgr);
    }

    std::vector<std::uint8_t> bgra(pixel_count * 4U);
    for (std::size_t i = 0; i < pixel_count; ++i) {
        bgra[i * 4U + 0U] = rgba8[i * 4U + 2U];
        bgra[i * 4U + 1U] = rgba8[i * 4U + 1U];
        bgra[i * 4U + 2U] = rgba8[i * 4U + 0U];
        bgra[i * 4U + 3U] = rgba8[i * 4U + 3U];
    }
    return writeWicFrame(output_path, resolved, width, height, GUID_WICPixelFormat32bppBGRA,
                         static_cast<UINT>(width * 4), bgra);
#else
    (void)output_path;
    (void)format;
    return std::unexpected("WIC export requires Windows");
#endif
}

std::expected<void, std::string> exportRgba16ToFile(std::span<const std::uint16_t> rgba16,
                                                    int width, int height,
                                                    const std::filesystem::path& output_path,
                                                    ImageExportFormat format) {
    if (width <= 0 || height <= 0) {
        return std::unexpected("Invalid image dimensions for 16-bit export");
    }
    const std::size_t pixel_count =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (rgba16.size() < pixel_count * 4U) {
        return std::unexpected("RGBA16 buffer smaller than width*height*4");
    }

    const ImageExportFormat resolved =
        (format == ImageExportFormat::AutoFromExtension) ? detectExportFormat(output_path) : format;
    if (!formatSupports16Bit(resolved)) {
        std::vector<std::uint8_t> rgba8(pixel_count * 4U);
        for (std::size_t i = 0; i < pixel_count * 4U; ++i) {
            rgba8[i] = static_cast<std::uint8_t>(
                (static_cast<std::uint32_t>(rgba16[i]) * 255U + 32767U) / 65535U);
        }
        return exportRgba8ToFile(rgba8, width, height, output_path, resolved);
    }

#ifdef _WIN32
    bool all_opaque = true;
    for (std::size_t i = 0; i < pixel_count; ++i) {
        if (rgba16[i * 4U + 3U] != 65535U) {
            all_opaque = false;
            break;
        }
    }

    if (all_opaque) {
        // WIC 48bppRGB expects host-endian uint16_t channels in [R, G, B] order.
        std::vector<std::uint16_t> rgb16(pixel_count * 3U);
        for (std::size_t i = 0; i < pixel_count; ++i) {
            rgb16[i * 3U + 0U] = rgba16[i * 4U + 0U];
            rgb16[i * 3U + 1U] = rgba16[i * 4U + 1U];
            rgb16[i * 3U + 2U] = rgba16[i * 4U + 2U];
        }
        const std::span<std::uint8_t> raw(reinterpret_cast<std::uint8_t*>(rgb16.data()),
                                          rgb16.size() * sizeof(std::uint16_t));
        return writeWicFrame(output_path, resolved, width, height, GUID_WICPixelFormat48bppRGB,
                             static_cast<UINT>(width * 6), raw);
    }

    std::vector<std::uint16_t> copy(rgba16.begin(), rgba16.begin() + pixel_count * 4U);
    const std::span<std::uint8_t> raw(reinterpret_cast<std::uint8_t*>(copy.data()),
                                      copy.size() * sizeof(std::uint16_t));
    return writeWicFrame(output_path, resolved, width, height, GUID_WICPixelFormat64bppRGBA,
                         static_cast<UINT>(width * 8), raw);
#else
    (void)output_path;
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

std::expected<ExportedRgba16, std::string> renderFrameToRgba16(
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
    auto px = renderer.renderOffscreenRgba16(frame.width, frame.height);
    if (!px.has_value()) {
        return std::unexpected(px.error());
    }
    return ExportedRgba16{frame.width, frame.height, std::move(*px)};
}

std::expected<void, std::string> exportFrameToFile(std::shared_ptr<D3D11Device> device,
                                                   const avs::FrameBuffer& frame,
                                                   const std::filesystem::path& output_path,
                                                   const ColorimetryOverrides& overrides,
                                                   ImageExportFormat format,
                                                   ImageBitDepth bit_depth) {
    const ImageExportFormat resolved =
        (format == ImageExportFormat::AutoFromExtension) ? detectExportFormat(output_path) : format;
    if (bit_depth == ImageBitDepth::Bit16 && formatSupports16Bit(resolved)) {
        auto rendered16 = renderFrameToRgba16(std::move(device), frame, overrides);
        if (!rendered16.has_value()) {
            return std::unexpected(rendered16.error());
        }
        return exportRgba16ToFile(rendered16->rgba16, rendered16->width, rendered16->height,
                                  output_path, resolved);
    }
    auto rendered = renderFrameToRgba8(std::move(device), frame, overrides);
    if (!rendered.has_value()) {
        return std::unexpected(rendered.error());
    }
    return exportRgba8ToFile(rendered->rgba8, rendered->width, rendered->height, output_path,
                             resolved);
}

}  // namespace avsprism::render
