#include "render/D3D11VideoRenderer.h"
#include "render/VideoShaders.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace avsprism::render {

D3D11VideoRenderer::D3D11VideoRenderer(std::shared_ptr<D3D11Device> device)
    : device_(std::move(device)) {}

D3D11VideoRenderer::~D3D11VideoRenderer() = default;

std::expected<void, std::string> D3D11VideoRenderer::initializePipeline() {
    if (pipeline_ready_) {
        return {};
    }
    if (!device_ || device_->device() == nullptr) {
        return std::unexpected("Null D3D11Device");
    }

    auto vs_blob = D3D11Device::compileHlsl(kVideoVertexShaderHlsl, "VSMain", "vs_5_0");
    if (!vs_blob.has_value()) {
        return std::unexpected(vs_blob.error());
    }
    auto ps_blob = D3D11Device::compileHlsl(kVideoPixelShaderHlsl, "PSMain", "ps_5_0");
    if (!ps_blob.has_value()) {
        return std::unexpected(ps_blob.error());
    }

    auto* dev = device_->device();
    if (FAILED(dev->CreateVertexShader((*vs_blob)->GetBufferPointer(), (*vs_blob)->GetBufferSize(),
                                       nullptr, &vs_))) {
        return std::unexpected("CreateVertexShader failed");
    }
    if (FAILED(dev->CreatePixelShader((*ps_blob)->GetBufferPointer(), (*ps_blob)->GetBufferSize(),
                                      nullptr, &ps_))) {
        return std::unexpected("CreatePixelShader failed");
    }

    D3D11_BUFFER_DESC cb_desc{};
    cb_desc.ByteWidth = sizeof(FrameShaderParams);
    cb_desc.Usage = D3D11_USAGE_DYNAMIC;
    cb_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&cb_desc, nullptr, &cb_a_)) ||
        FAILED(dev->CreateBuffer(&cb_desc, nullptr, &cb_b_))) {
        return std::unexpected("CreateBuffer failed for FrameShaderParams");
    }

    D3D11_SAMPLER_DESC samp{};
    samp.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.MaxLOD = D3D11_FLOAT32_MAX;
    samp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    if (FAILED(dev->CreateSamplerState(&samp, &samp_point_))) {
        return std::unexpected("CreateSamplerState(point) failed");
    }
    samp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    if (FAILED(dev->CreateSamplerState(&samp, &samp_linear_))) {
        return std::unexpected("CreateSamplerState(linear) failed");
    }

    D3D11_RASTERIZER_DESC rdesc{};
    rdesc.FillMode = D3D11_FILL_SOLID;
    rdesc.CullMode = D3D11_CULL_NONE;
    if (FAILED(dev->CreateRasterizerState(&rdesc, &rast_state_))) {
        return std::unexpected("CreateRasterizerState failed");
    }

    const std::uint32_t zero_px = 0;
    D3D11_TEXTURE2D_DESC ddesc{};
    ddesc.Width = 1;
    ddesc.Height = 1;
    ddesc.MipLevels = 1;
    ddesc.ArraySize = 1;
    ddesc.Format = DXGI_FORMAT_R8_UNORM;
    ddesc.SampleDesc.Count = 1;
    ddesc.Usage = D3D11_USAGE_IMMUTABLE;
    ddesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init_data{&zero_px, 4, 4};
    if (FAILED(dev->CreateTexture2D(&ddesc, &init_data, &dummy_tex_)) ||
        FAILED(dev->CreateShaderResourceView(dummy_tex_.Get(), nullptr, &dummy_srv_))) {
        return std::unexpected("Failed to create dummy 1x1 shader texture");
    }

    pipeline_ready_ = true;
    return {};
}

std::expected<void, std::string> D3D11VideoRenderer::attachToHwnd(HWND hwnd, int width,
                                                                  int height) {
    if (auto init = initializePipeline(); !init.has_value()) {
        return init;
    }
    if (hwnd == nullptr) {
        return std::unexpected("Invalid null HWND");
    }

    hwnd_ = hwnd;
    swap_w_ = std::max(1, width);
    swap_h_ = std::max(1, height);
    display_color_ = device_->queryDisplayColor(hwnd_);
    swapchain_is_10bit_ = true;
    hdr_swapchain_active_ = false;

    backbuffer_rtv_.Reset();
    swap_chain_.Reset();

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = static_cast<UINT>(swap_w_);
    desc.Height = static_cast<UINT>(swap_h_);
    desc.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = device_->allowTearing() ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

    Microsoft::WRL::ComPtr<IDXGISwapChain1> sc1;
    HRESULT hr = device_->factory()->CreateSwapChainForHwnd(device_->device(), hwnd_, &desc,
                                                            nullptr, nullptr, &sc1);
    if (FAILED(hr)) {
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        swapchain_is_10bit_ = false;
        hr = device_->factory()->CreateSwapChainForHwnd(device_->device(), hwnd_, &desc, nullptr,
                                                        nullptr, &sc1);
        if (FAILED(hr)) {
            return std::unexpected(std::format("CreateSwapChainForHwnd failed (0x{:08X})",
                                               static_cast<unsigned long>(hr)));
        }
    }

    (void)device_->factory()->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
    if (FAILED(sc1.As(&swap_chain_))) {
        return std::unexpected("Failed to acquire IDXGISwapChain3");
    }

    // Always start in 10-bit SDR Rec.709 (P709) so Windows 11 DWM renders SDR videos with exact
    // Rec.709 primaries and user SDR brightness; HDR10 (G2084_P2020) engages dynamically for real
    // PQ/HLG sources or explicit ForceHdr10 mode.
    (void)swap_chain_->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);

    return createSwapChainRtv();
}

void D3D11VideoRenderer::syncSwapChainColorSpace(bool want_hdr10) {
    if (!swap_chain_) {
        hdr_swapchain_active_ = false;
        return;
    }
    const bool target = want_hdr10 && swapchain_is_10bit_ && display_color_.supports_hdr;
    if (target == hdr_swapchain_active_) {
        return;
    }
    if (target) {
        if (SUCCEEDED(swap_chain_->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020))) {
            hdr_swapchain_active_ = true;
            return;
        }
    }
    (void)swap_chain_->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    hdr_swapchain_active_ = false;
}

std::expected<void, std::string> D3D11VideoRenderer::createSwapChainRtv() {
    backbuffer_rtv_.Reset();
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backbuffer;
    if (FAILED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&backbuffer)))) {
        return std::unexpected("SwapChain::GetBuffer failed");
    }
    if (FAILED(device_->device()->CreateRenderTargetView(backbuffer.Get(), nullptr,
                                                         &backbuffer_rtv_))) {
        return std::unexpected("CreateRenderTargetView failed");
    }
    return {};
}

std::expected<void, std::string> D3D11VideoRenderer::resize(int width, int height) {
    if (!swap_chain_) {
        return {};
    }
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    if (w == swap_w_ && h == swap_h_) {
        return {};
    }

    swap_w_ = w;
    swap_h_ = h;
    backbuffer_rtv_.Reset();
    device_->context()->OMSetRenderTargets(0, nullptr, nullptr);

    const UINT flags = device_->allowTearing() ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    const HRESULT hr = swap_chain_->ResizeBuffers(0, static_cast<UINT>(w), static_cast<UINT>(h),
                                                  DXGI_FORMAT_UNKNOWN, flags);
    if (FAILED(hr)) {
        return std::unexpected(std::format("ResizeBuffers({}x{}) failed (0x{:08X})", w, h,
                                           static_cast<unsigned long>(hr)));
    }
    return createSwapChainRtv();
}

std::expected<void, std::string> D3D11VideoRenderer::uploadPrimaryFrame(
    const avs::FrameBuffer& frame) {
    if (auto init = initializePipeline(); !init.has_value()) {
        return init;
    }
    const auto resolved = resolveColorimetry(frame, state_.colorimetry);
    const bool want_hdr10 =
        (state_.colorimetry.hdr_output_mode == HdrOutputMode::ForceHdr10) ||
        (state_.colorimetry.hdr_output_mode == HdrOutputMode::Auto && resolved.is_hdr_source);
    syncSwapChainColorSpace(want_hdr10);
    return uploadFrameToGpuSlot(*device_, frame, state_.colorimetry, hdr_swapchain_active_, slot_a_);
}

std::expected<void, std::string> D3D11VideoRenderer::uploadCompareFrame(
    const avs::FrameBuffer& frame) {
    if (auto init = initializePipeline(); !init.has_value()) {
        return init;
    }
    return uploadFrameToGpuSlot(*device_, frame, state_.colorimetry, hdr_swapchain_active_, slot_b_);
}

void D3D11VideoRenderer::clearPrimaryFrame() {
    slot_a_.valid = false;
}

void D3D11VideoRenderer::clearCompareFrame() {
    slot_b_.valid = false;
}

float D3D11VideoRenderer::effectiveZoom(int viewport_w, int viewport_h) const noexcept {
    if (!slot_a_.valid || slot_a_.width <= 0 || slot_a_.height <= 0 || viewport_w <= 0 ||
        viewport_h <= 0) {
        return 1.0f;
    }
    const float avail_w = (state_.compare_mode == CompareMode::SideBySide && slot_b_.valid)
                              ? (static_cast<float>(viewport_w) * 0.5f)
                              : static_cast<float>(viewport_w);
    const float avail_h = static_cast<float>(viewport_h);
    if (state_.fit_to_window) {
        return std::min(avail_w / static_cast<float>(slot_a_.width),
                        avail_h / static_cast<float>(slot_a_.height));
    }
    return std::clamp(state_.zoom, 0.05f, 32.0f);
}

void D3D11VideoRenderer::computeViewportUv(int target_w, int target_h, std::array<float, 4>& out_uv,
                                           float& out_zoom) const noexcept {
    const float zoom = effectiveZoom(target_w, target_h);
    out_zoom = zoom;
    const float eff_w = (state_.compare_mode == CompareMode::SideBySide && slot_b_.valid)
                            ? (static_cast<float>(target_w) * 0.5f)
                            : static_cast<float>(target_w);
    const float eff_h = static_cast<float>(target_h);
    const float disp_w = static_cast<float>(slot_a_.width) * zoom;
    const float disp_h = static_cast<float>(slot_a_.height) * zoom;

    const float scale_x = eff_w / std::max(disp_w, 1.0f);
    const float scale_y = eff_h / std::max(disp_h, 1.0f);
    out_uv = {scale_x, scale_y, 0.5f - 0.5f * scale_x - state_.pan_x,
              0.5f - 0.5f * scale_y - state_.pan_y};
}

void D3D11VideoRenderer::drawIntoTarget(ID3D11RenderTargetView* rtv, int target_w, int target_h) {
    auto* ctx = device_->context();
    const float clear_col[4] = {0.07f, 0.07f, 0.09f, 1.0f};
    ctx->ClearRenderTargetView(rtv, clear_col);
    if (!slot_a_.valid || !pipeline_ready_) {
        return;
    }

    FrameShaderParams pa = slot_a_.base_params;
    FrameShaderParams pb = slot_b_.valid ? slot_b_.base_params : slot_a_.base_params;

    float zoom = 1.0f;
    computeViewportUv(target_w, target_h, pa.viewport_uv, zoom);
    const CompareMode cmp = slot_b_.valid ? state_.compare_mode : CompareMode::Single;
    pa.view_params[0] = static_cast<float>(state_.colorimetry.channel_view);
    pa.view_params[2] = static_cast<float>(cmp);
    pa.view_params[3] = std::clamp(state_.split_pos, 0.0f, 1.0f);
    const int extra_flags = (state_.show_pixel_grid ? 1 : 0) |
                            (state_.colorimetry.show_alpha_checkerboard ? 2 : 0) |
                            (state_.flip_horizontal ? 4 : 0) |
                            (state_.flip_vertical ? 8 : 0) |
                            (state_.crop_overlay.enabled ? 16 : 0);
    const int crop_edge_bits =
        state_.crop_overlay.enabled
            ? ((static_cast<int>(state_.crop_overlay.highlight_edge) & 15) << 4)
            : 0;
    const int overlay_flags =
        (state_.split_orientation == SplitOrientation::Horizontal ? 1 : 0) |
        (state_.split_swap ? 2 : 0) |
        (state_.split_hovered ? 4 : 0) |
        (state_.split_dragging ? 8 : 0) |
        crop_edge_bits |
        ((state_.crop_overlay.enabled && state_.crop_overlay.dragging) ? 256 : 0);
    pa.extra_params = {zoom, state_.diff_gain, static_cast<float>(extra_flags),
                       static_cast<float>(target_w)};
    pa.overlay_params = {static_cast<float>(target_h),
                         std::clamp(state_.split_handle_pos, 0.05f, 0.95f),
                         std::clamp(state_.dpi_scale, 1.0f, 4.0f),
                         static_cast<float>(overlay_flags)};
    if (state_.crop_overlay.enabled) {
        const int cl = std::clamp(state_.crop_overlay.left, 0, std::max(0, slot_a_.width - 1));
        const int cr =
            std::clamp(state_.crop_overlay.right, 0, std::max(0, slot_a_.width - 1 - cl));
        const int ct = std::clamp(state_.crop_overlay.top, 0, std::max(0, slot_a_.height - 1));
        const int cb =
            std::clamp(state_.crop_overlay.bottom, 0, std::max(0, slot_a_.height - 1 - ct));
        pa.crop_rect = {static_cast<float>(cl), static_cast<float>(ct),
                        static_cast<float>(slot_a_.width - cr),
                        static_cast<float>(slot_a_.height - cb)};
    } else {
        pa.crop_rect = {0.0f, 0.0f, static_cast<float>(slot_a_.width),
                        static_cast<float>(slot_a_.height)};
    }

    D3D11_MAPPED_SUBRESOURCE ma{};
    if (SUCCEEDED(ctx->Map(cb_a_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ma))) {
        std::memcpy(ma.pData, &pa, sizeof(pa));
        ctx->Unmap(cb_a_.Get(), 0);
    }
    D3D11_MAPPED_SUBRESOURCE mb{};
    if (SUCCEEDED(ctx->Map(cb_b_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mb))) {
        std::memcpy(mb.pData, &pb, sizeof(pb));
        ctx->Unmap(cb_b_.Get(), 0);
    }

    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(target_w);
    vp.Height = static_cast<float>(target_h);
    vp.MaxDepth = 1.0f;

    ID3D11ShaderResourceView* srvs[8] = {};
    for (int i = 0; i < 4; ++i) {
        srvs[i] = slot_a_.planes[static_cast<std::size_t>(i)].srv
                      ? slot_a_.planes[static_cast<std::size_t>(i)].srv.Get()
                      : dummy_srv_.Get();
        srvs[4 + i] = (slot_b_.valid && slot_b_.planes[static_cast<std::size_t>(i)].srv)
                          ? slot_b_.planes[static_cast<std::size_t>(i)].srv.Get()
                          : dummy_srv_.Get();
    }
    ID3D11Buffer* cbs[2] = {cb_a_.Get(), cb_b_.Get()};
    ID3D11SamplerState* samps[2] = {samp_point_.Get(), samp_linear_.Get()};

    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(rast_state_.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetShader(vs_.Get(), nullptr, 0);
    ctx->PSSetShader(ps_.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 2, cbs);
    ctx->PSSetShaderResources(0, 8, srvs);
    ctx->PSSetSamplers(0, 2, samps);
    ctx->Draw(3, 0);

    ID3D11ShaderResourceView* null_srvs[8] = {};
    ctx->PSSetShaderResources(0, 8, null_srvs);
}

std::expected<void, std::string> D3D11VideoRenderer::renderAndPresent(bool vsync) {
    if (!swap_chain_ || !backbuffer_rtv_) {
        return std::unexpected("SwapChain not attached");
    }
    drawIntoTarget(backbuffer_rtv_.Get(), swap_w_, swap_h_);
    const UINT sync_interval = vsync ? 1u : 0u;
    const UINT flags = (!vsync && device_->allowTearing()) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
    const HRESULT hr = swap_chain_->Present(sync_interval, flags);
    if (FAILED(hr)) {
        return std::unexpected(std::format("SwapChain::Present failed (0x{:08X})",
                                           static_cast<unsigned long>(hr)));
    }
    return {};
}

std::expected<std::vector<std::uint8_t>, std::string> D3D11VideoRenderer::renderOffscreenRgba8(
    int width, int height) {
    if (auto init = initializePipeline(); !init.has_value()) {
        return std::unexpected(init.error());
    }
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    auto* dev = device_->device();
    auto* ctx = device_->context();

    D3D11_TEXTURE2D_DESC rt_desc{};
    rt_desc.Width = static_cast<UINT>(w);
    rt_desc.Height = static_cast<UINT>(h);
    rt_desc.MipLevels = 1;
    rt_desc.ArraySize = 1;
    rt_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rt_desc.SampleDesc.Count = 1;
    rt_desc.Usage = D3D11_USAGE_DEFAULT;
    rt_desc.BindFlags = D3D11_BIND_RENDER_TARGET;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> rt_tex;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(dev->CreateTexture2D(&rt_desc, nullptr, &rt_tex)) ||
        FAILED(dev->CreateRenderTargetView(rt_tex.Get(), nullptr, &rtv))) {
        return std::unexpected("Failed to create offscreen render target");
    }

    const bool prev_hdr = hdr_swapchain_active_;
    hdr_swapchain_active_ = false;
    slot_a_.base_params.view_params[1] = 0.0f;
    drawIntoTarget(rtv.Get(), w, h);
    hdr_swapchain_active_ = prev_hdr;

    D3D11_TEXTURE2D_DESC st_desc = rt_desc;
    st_desc.Usage = D3D11_USAGE_STAGING;
    st_desc.BindFlags = 0;
    st_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    if (FAILED(dev->CreateTexture2D(&st_desc, nullptr, &staging))) {
        return std::unexpected("Failed to create staging readback texture");
    }
    ctx->CopyResource(staging.Get(), rt_tex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return std::unexpected("Failed to map readback texture");
    }

    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    const auto* src = static_cast<const std::uint8_t*>(mapped.pData);
    for (int y = 0; y < h; ++y) {
        std::memcpy(rgba.data() + static_cast<std::size_t>(y) * w * 4,
                    src + static_cast<std::size_t>(y) * mapped.RowPitch,
                    static_cast<std::size_t>(w) * 4);
    }
    ctx->Unmap(staging.Get(), 0);
    return rgba;
}

std::expected<std::vector<std::uint16_t>, std::string> D3D11VideoRenderer::renderOffscreenRgba16(
    int width, int height) {
    if (auto init = initializePipeline(); !init.has_value()) {
        return std::unexpected(init.error());
    }
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    auto* dev = device_->device();
    auto* ctx = device_->context();

    D3D11_TEXTURE2D_DESC rt_desc{};
    rt_desc.Width = static_cast<UINT>(w);
    rt_desc.Height = static_cast<UINT>(h);
    rt_desc.MipLevels = 1;
    rt_desc.ArraySize = 1;
    rt_desc.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    rt_desc.SampleDesc.Count = 1;
    rt_desc.Usage = D3D11_USAGE_DEFAULT;
    rt_desc.BindFlags = D3D11_BIND_RENDER_TARGET;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> rt_tex;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(dev->CreateTexture2D(&rt_desc, nullptr, &rt_tex)) ||
        FAILED(dev->CreateRenderTargetView(rt_tex.Get(), nullptr, &rtv))) {
        return std::unexpected("Failed to create 16-bit offscreen render target");
    }

    const bool prev_hdr = hdr_swapchain_active_;
    hdr_swapchain_active_ = false;
    slot_a_.base_params.view_params[1] = 0.0f;
    slot_b_.base_params.view_params[1] = 0.0f;
    drawIntoTarget(rtv.Get(), w, h);
    hdr_swapchain_active_ = prev_hdr;

    D3D11_TEXTURE2D_DESC st_desc = rt_desc;
    st_desc.Usage = D3D11_USAGE_STAGING;
    st_desc.BindFlags = 0;
    st_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    if (FAILED(dev->CreateTexture2D(&st_desc, nullptr, &staging))) {
        return std::unexpected("Failed to create 16-bit staging readback texture");
    }
    ctx->CopyResource(staging.Get(), rt_tex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return std::unexpected("Failed to map 16-bit readback texture");
    }

    std::vector<std::uint16_t> rgba16(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) *
                                      4U);
    const auto* src = static_cast<const std::uint8_t*>(mapped.pData);
    const std::size_t row_bytes = static_cast<std::size_t>(w) * 4U * sizeof(std::uint16_t);
    for (int y = 0; y < h; ++y) {
        std::memcpy(rgba16.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4U,
                    src + static_cast<std::size_t>(y) * mapped.RowPitch, row_bytes);
    }
    ctx->Unmap(staging.Get(), 0);
    return rgba16;
}

std::optional<std::pair<int, int>> D3D11VideoRenderer::screenToImagePixel(
    double sx, double sy, int viewport_w, int viewport_h) const noexcept {
    if (!slot_a_.valid || viewport_w <= 0 || viewport_h <= 0) {
        return std::nullopt;
    }
    double u = sx / static_cast<double>(viewport_w);
    const double v = sy / static_cast<double>(viewport_h);
    if (state_.compare_mode == CompareMode::SideBySide && slot_b_.valid) {
        u = (u >= 0.5) ? (u - 0.5) * 2.0 : u * 2.0;
    }
    std::array<float, 4> uv_xform{};
    float zoom = 1.0f;
    computeViewportUv(viewport_w, viewport_h, uv_xform, zoom);

    double img_u = u * uv_xform[0] + uv_xform[2];
    double img_v = v * uv_xform[1] + uv_xform[3];
    if (img_u < 0.0 || img_u >= 1.0 || img_v < 0.0 || img_v >= 1.0) {
        return std::nullopt;
    }
    if (state_.flip_horizontal) {
        img_u = std::clamp(1.0 - img_u, 0.0, 0.9999999);
    }
    if (state_.flip_vertical) {
        img_v = std::clamp(1.0 - img_v, 0.0, 0.9999999);
    }
    const int px = std::clamp(static_cast<int>(std::floor(img_u * slot_a_.width)), 0,
                              slot_a_.width - 1);
    const int py = std::clamp(static_cast<int>(std::floor(img_v * slot_a_.height)), 0,
                              slot_a_.height - 1);
    return std::make_pair(px, py);
}

std::optional<std::pair<double, double>> D3D11VideoRenderer::screenToImageCoordClamped(
    double sx, double sy, int viewport_w, int viewport_h) const noexcept {
    if (!slot_a_.valid || viewport_w <= 0 || viewport_h <= 0) {
        return std::nullopt;
    }
    double u = sx / static_cast<double>(viewport_w);
    const double v = sy / static_cast<double>(viewport_h);
    if (state_.compare_mode == CompareMode::SideBySide && slot_b_.valid) {
        u = (u >= 0.5) ? (u - 0.5) * 2.0 : u * 2.0;
    }
    std::array<float, 4> uv_xform{};
    float zoom = 1.0f;
    computeViewportUv(viewport_w, viewport_h, uv_xform, zoom);

    double img_u = std::clamp(u * uv_xform[0] + uv_xform[2], 0.0, 1.0);
    double img_v = std::clamp(v * uv_xform[1] + uv_xform[3], 0.0, 1.0);
    if (state_.flip_horizontal) {
        img_u = 1.0 - img_u;
    }
    if (state_.flip_vertical) {
        img_v = 1.0 - img_v;
    }
    return std::make_pair(img_u * static_cast<double>(slot_a_.width),
                          img_v * static_cast<double>(slot_a_.height));
}

ID3D11ShaderResourceView* D3D11VideoRenderer::primaryPlaneSrv(int plane_index) const noexcept {
    if (!slot_a_.valid || plane_index < 0 || plane_index >= 4) {
        return nullptr;
    }
    return slot_a_.planes[static_cast<std::size_t>(plane_index)].srv.Get();
}

}  // namespace avsprism::render
