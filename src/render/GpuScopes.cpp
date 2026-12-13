#include "render/GpuScopes.h"
#include "render/GpuScopeShaders.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <cstring>

namespace avsprism::render {

namespace {

struct ScopeCbData {
    std::uint32_t mode = 0;
    std::uint32_t stride = 1;
    std::uint32_t out_w = 512;
    std::uint32_t out_h = 256;
    float black_threshold = 0.06f;
    float gain = 1.5f;
    std::uint32_t pixel_count = 1;
    std::uint32_t pad = 0;
};
static_assert(sizeof(ScopeCbData) % 16 == 0);

constexpr int kScopeTexW = 512;
constexpr int kScopeTexH = 256;
constexpr std::uint32_t kHistElements = 4U * 256U;
constexpr std::uint32_t kGridElements = 3U * 256U * 256U;

std::expected<Microsoft::WRL::ComPtr<ID3DBlob>, std::string> compileCs(std::string_view src,
                                                                       const char* entry) {
    Microsoft::WRL::ComPtr<ID3DBlob> blob;
    Microsoft::WRL::ComPtr<ID3DBlob> err;
    const HRESULT hr = D3DCompile(src.data(), src.size(), "GpuScopes.hlsl", nullptr, nullptr, entry,
                                  "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &err);
    if (FAILED(hr) || !blob) {
        std::string msg = "DirectCompute compile failed for ";
        msg += entry;
        if (err) {
            msg += ": ";
            msg.append(static_cast<const char*>(err->GetBufferPointer()), err->GetBufferSize());
        }
        return std::unexpected(std::move(msg));
    }
    return blob;
}

std::expected<void, std::string> createStructuredRwBuffer(
    ID3D11Device* dev, std::uint32_t elem_count, Microsoft::WRL::ComPtr<ID3D11Buffer>& buf,
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>& uav,
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>* srv = nullptr) {
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = elem_count * sizeof(std::uint32_t);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS | (srv ? D3D11_BIND_SHADER_RESOURCE : 0U);
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = sizeof(std::uint32_t);
    if (FAILED(dev->CreateBuffer(&bd, nullptr, &buf))) {
        return std::unexpected("Failed to create DirectCompute structured buffer");
    }

    D3D11_UNORDERED_ACCESS_VIEW_DESC udesc{};
    udesc.Format = DXGI_FORMAT_UNKNOWN;
    udesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    udesc.Buffer.NumElements = elem_count;
    if (FAILED(dev->CreateUnorderedAccessView(buf.Get(), &udesc, &uav))) {
        return std::unexpected("Failed to create DirectCompute UAV");
    }

    if (srv != nullptr) {
        D3D11_SHADER_RESOURCE_VIEW_DESC sdesc{};
        sdesc.Format = DXGI_FORMAT_UNKNOWN;
        sdesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        sdesc.Buffer.NumElements = elem_count;
        if (FAILED(dev->CreateShaderResourceView(buf.Get(), &sdesc, srv->GetAddressOf()))) {
            return std::unexpected("Failed to create DirectCompute SRV");
        }
    }
    return {};
}

}  // namespace

std::string AutocropRect::formatAvsCrop() const {
    return "Crop(" + std::to_string(left) + ", " + std::to_string(top) + ", " +
           std::to_string(-right) + ", " + std::to_string(-bottom) + ")";
}

GpuScopes::GpuScopes(std::shared_ptr<D3D11Device> device) : device_(std::move(device)) {}
GpuScopes::~GpuScopes() = default;

std::expected<void, std::string> GpuScopes::initialize() {
    if (ready_) {
        return {};
    }
    if (!device_ || device_->device() == nullptr) {
        return std::unexpected("D3D11Device not initialized");
    }
    ID3D11Device* dev = device_->device();

    auto cs_a = compileCs(kGpuScopeComputeHlsl, "CSAnalyze");
    if (!cs_a.has_value()) {
        return std::unexpected(cs_a.error());
    }
    if (FAILED(dev->CreateComputeShader((*cs_a)->GetBufferPointer(), (*cs_a)->GetBufferSize(),
                                        nullptr, &cs_analyze_))) {
        return std::unexpected("CreateComputeShader(CSAnalyze) failed");
    }

    auto cs_r = compileCs(kGpuScopeComputeHlsl, "CSRenderScope");
    if (!cs_r.has_value()) {
        return std::unexpected(cs_r.error());
    }
    if (FAILED(dev->CreateComputeShader((*cs_r)->GetBufferPointer(), (*cs_r)->GetBufferSize(),
                                        nullptr, &cs_render_))) {
        return std::unexpected("CreateComputeShader(CSRenderScope) failed");
    }

    D3D11_BUFFER_DESC cbd{};
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    cbd.ByteWidth = sizeof(FrameShaderParams);
    if (FAILED(dev->CreateBuffer(&cbd, nullptr, &cb_frame_))) {
        return std::unexpected("Failed to create scope FrameShaderParams CB");
    }
    cbd.ByteWidth = sizeof(ScopeCbData);
    if (FAILED(dev->CreateBuffer(&cbd, nullptr, &cb_scope_))) {
        return std::unexpected("Failed to create ScopeCbData CB");
    }

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (FAILED(dev->CreateSamplerState(&sd, &samp_linear_))) {
        return std::unexpected("Failed to create compute sampler");
    }

    if (auto r = createStructuredRwBuffer(dev, kHistElements, hist_buf_, hist_uav_, &hist_srv_);
        !r.has_value()) {
        return r;
    }
    if (auto r = createStructuredRwBuffer(dev, kGridElements, grid_buf_, grid_uav_, &grid_srv_);
        !r.has_value()) {
        return r;
    }
    if (auto r = createStructuredRwBuffer(dev, 4U, bounds_buf_, bounds_uav_, nullptr);
        !r.has_value()) {
        return r;
    }

    // Staging readback buffers
    D3D11_BUFFER_DESC stg{};
    stg.Usage = D3D11_USAGE_STAGING;
    stg.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stg.ByteWidth = kHistElements * sizeof(std::uint32_t);
    if (FAILED(dev->CreateBuffer(&stg, nullptr, &hist_staging_))) {
        return std::unexpected("Failed to create histogram staging buffer");
    }
    stg.ByteWidth = 4U * sizeof(std::uint32_t);
    if (FAILED(dev->CreateBuffer(&stg, nullptr, &bounds_staging_))) {
        return std::unexpected("Failed to create autocrop bounds staging buffer");
    }

    // Output RGBA8 RWTexture2D + staging readback
    D3D11_TEXTURE2D_DESC td{};
    td.Width = kScopeTexW;
    td.Height = kScopeTexH;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &out_tex_)) ||
        FAILED(dev->CreateUnorderedAccessView(out_tex_.Get(), nullptr, &out_uav_))) {
        return std::unexpected("Failed to create GPU scope output texture");
    }

    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &out_staging_))) {
        return std::unexpected("Failed to create GPU scope staging texture");
    }

    // 1x1 black dummy texture for unused plane SRV slots
    D3D11_TEXTURE2D_DESC dtd{};
    dtd.Width = 1;
    dtd.Height = 1;
    dtd.MipLevels = 1;
    dtd.ArraySize = 1;
    dtd.Format = DXGI_FORMAT_R8_UNORM;
    dtd.SampleDesc.Count = 1;
    dtd.Usage = D3D11_USAGE_IMMUTABLE;
    dtd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const std::uint8_t zero = 0;
    D3D11_SUBRESOURCE_DATA init{&zero, 1, 0};
    if (FAILED(dev->CreateTexture2D(&dtd, &init, &dummy_tex_)) ||
        FAILED(dev->CreateShaderResourceView(dummy_tex_.Get(), nullptr, &dummy_srv_))) {
        return std::unexpected("Failed to create compute dummy texture");
    }

    ready_ = true;
    return {};
}

std::expected<void, std::string> GpuScopes::dispatchAnalyze(const UploadedFrameSlot& slot,
                                                            ScopeMode mode, float black_threshold) {
    if (!ready_) {
        if (auto r = initialize(); !r.has_value()) {
            return r;
        }
    }
    ID3D11DeviceContext* ctx = device_->context();

    const std::uint32_t zeros[4]{0, 0, 0, 0};
    ctx->ClearUnorderedAccessViewUint(hist_uav_.Get(), zeros);
    if (mode != ScopeMode::Histogram) {
        ctx->ClearUnorderedAccessViewUint(grid_uav_.Get(), zeros);
    }

    const std::uint32_t init_bounds[4]{
        static_cast<std::uint32_t>(slot.width), static_cast<std::uint32_t>(slot.height), 0U, 0U};
    ctx->UpdateSubresource(bounds_buf_.Get(), 0, nullptr, init_bounds, 0, 0);

    const std::uint32_t stride = (slot.width > 2048 || slot.height > 1200) ? 2U : 1U;
    const std::uint32_t sw = (static_cast<std::uint32_t>(slot.width) + stride - 1U) / stride;
    const std::uint32_t sh = (static_cast<std::uint32_t>(slot.height) + stride - 1U) / stride;
    const std::uint32_t out_w = (mode == ScopeMode::Vectorscope) ? 256U : kScopeTexW;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(ctx->Map(cb_frame_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &slot.base_params, sizeof(FrameShaderParams));
        ctx->Unmap(cb_frame_.Get(), 0);
    }

    ScopeCbData scb{};
    scb.mode = static_cast<std::uint32_t>(mode);
    scb.stride = stride;
    scb.out_w = out_w;
    scb.out_h = kScopeTexH;
    scb.black_threshold = black_threshold;
    scb.gain = (mode == ScopeMode::Vectorscope) ? 2.5f : 1.8f;
    scb.pixel_count = std::max(1U, sw * sh);
    if (SUCCEEDED(ctx->Map(cb_scope_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &scb, sizeof(ScopeCbData));
        ctx->Unmap(cb_scope_.Get(), 0);
    }

    ID3D11Buffer* cbs[2]{cb_frame_.Get(), cb_scope_.Get()};
    ID3D11SamplerState* samps[1]{samp_linear_.Get()};
    ID3D11ShaderResourceView* srvs[4]{
        slot.planes[0].srv ? slot.planes[0].srv.Get() : dummy_srv_.Get(),
        slot.planes[1].srv ? slot.planes[1].srv.Get() : dummy_srv_.Get(),
        slot.planes[2].srv ? slot.planes[2].srv.Get() : dummy_srv_.Get(),
        slot.planes[3].srv ? slot.planes[3].srv.Get() : dummy_srv_.Get(),
    };
    ID3D11UnorderedAccessView* uavs[3]{hist_uav_.Get(), grid_uav_.Get(), bounds_uav_.Get()};

    ctx->CSSetShader(cs_analyze_.Get(), nullptr, 0);
    ctx->CSSetConstantBuffers(0, 2, cbs);
    ctx->CSSetSamplers(0, 1, samps);
    ctx->CSSetShaderResources(0, 4, srvs);
    ctx->CSSetUnorderedAccessViews(0, 3, uavs, nullptr);
    ctx->Dispatch((sw + 15U) / 16U, (sh + 15U) / 16U, 1U);

    ID3D11UnorderedAccessView* null_uavs[3]{nullptr, nullptr, nullptr};
    ID3D11ShaderResourceView* null_srvs[4]{nullptr, nullptr, nullptr, nullptr};
    ctx->CSSetUnorderedAccessViews(0, 3, null_uavs, nullptr);
    ctx->CSSetShaderResources(0, 4, null_srvs);
    return {};
}

std::expected<AutocropRect, std::string> GpuScopes::readAutocropBounds(int frame_w, int frame_h,
                                                                       int mod_align) {
    ID3D11DeviceContext* ctx = device_->context();
    ctx->CopyResource(bounds_staging_.Get(), bounds_buf_.Get());

    AutocropRect rect;
    rect.frame_width = frame_w;
    rect.frame_height = frame_h;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(bounds_staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return std::unexpected("Failed to map autocrop bounds staging buffer");
    }
    std::uint32_t b[4]{};
    std::memcpy(b, mapped.pData, sizeof(b));
    ctx->Unmap(bounds_staging_.Get(), 0);

    if (b[0] > b[2] || b[1] > b[3] || static_cast<int>(b[0]) >= frame_w ||
        static_cast<int>(b[1]) >= frame_h) {
        rect.valid = false;
        return rect;
    }

    const int mod = std::max(1, mod_align);
    int left = static_cast<int>(b[0]);
    int top = static_cast<int>(b[1]);
    int right = frame_w - 1 - static_cast<int>(b[2]);
    int bottom = frame_h - 1 - static_cast<int>(b[3]);

    // Round inward/outward cleanly to mod_align while guaranteeing non-empty result
    left = (left / mod) * mod;
    top = (top / mod) * mod;
    right = (right / mod) * mod;
    bottom = (bottom / mod) * mod;

    if (frame_w - left - right < mod) {
        left = right = 0;
    }
    if (frame_h - top - bottom < mod) {
        top = bottom = 0;
    }

    rect.left = left;
    rect.top = top;
    rect.right = right;
    rect.bottom = bottom;
    rect.valid = true;
    return rect;
}

std::expected<ScopeAnalysisResult, std::string> GpuScopes::computeScope(
    const avs::FrameBuffer& frame, ScopeMode mode, const ColorimetryOverrides& overrides,
    int mod_align, float black_threshold) {
    if (!ready_) {
        if (auto r = initialize(); !r.has_value()) {
            return std::unexpected(r.error());
        }
    }
    if (auto up = uploadFrameToGpuSlot(*device_, frame, overrides, false, upload_slot_);
        !up.has_value()) {
        return std::unexpected(up.error());
    }
    if (auto da = dispatchAnalyze(upload_slot_, mode, black_threshold); !da.has_value()) {
        return std::unexpected(da.error());
    }

    ID3D11DeviceContext* ctx = device_->context();
    const int out_w = (mode == ScopeMode::Vectorscope) ? 256 : kScopeTexW;
    const int out_h = kScopeTexH;

    ID3D11ShaderResourceView* r_srvs[2]{hist_srv_.Get(), grid_srv_.Get()};
    ID3D11UnorderedAccessView* r_uavs[1]{out_uav_.Get()};
    ID3D11Buffer* cbs[2]{cb_frame_.Get(), cb_scope_.Get()};

    ctx->CSSetShader(cs_render_.Get(), nullptr, 0);
    ctx->CSSetConstantBuffers(0, 2, cbs);
    ctx->CSSetShaderResources(0, 2, r_srvs);
    ctx->CSSetUnorderedAccessViews(0, 1, r_uavs, nullptr);
    ctx->Dispatch(static_cast<UINT>((out_w + 15) / 16), static_cast<UINT>((out_h + 15) / 16), 1U);

    ID3D11UnorderedAccessView* null_uav[1]{nullptr};
    ID3D11ShaderResourceView* null_srvs[2]{nullptr, nullptr};
    ctx->CSSetUnorderedAccessViews(0, 1, null_uav, nullptr);
    ctx->CSSetShaderResources(0, 2, null_srvs);

    // Read back rendered scope image + autocrop bounds
    ctx->CopyResource(out_staging_.Get(), out_tex_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(out_staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return std::unexpected("Failed to map GPU scope output staging texture");
    }

    ScopeAnalysisResult res;
    res.image.width = out_w;
    res.image.height = out_h;
    res.image.rgba8.resize(static_cast<std::size_t>(out_w) * static_cast<std::size_t>(out_h) * 4U);
    const auto* src_bytes = static_cast<const std::uint8_t*>(mapped.pData);
    for (int y = 0; y < out_h; ++y) {
        std::memcpy(res.image.rgba8.data() + static_cast<std::size_t>(y) * out_w * 4U,
                    src_bytes + static_cast<std::size_t>(y) * mapped.RowPitch,
                    static_cast<std::size_t>(out_w) * 4U);
    }
    ctx->Unmap(out_staging_.Get(), 0);

    auto crop = readAutocropBounds(upload_slot_.width, upload_slot_.height, mod_align);
    if (!crop.has_value()) {
        return std::unexpected(crop.error());
    }
    res.autocrop = *crop;
    return res;
}

std::expected<HistogramData, std::string> GpuScopes::readLastHistogram() {
    if (!ready_) {
        return std::unexpected("GpuScopes not initialized");
    }
    ID3D11DeviceContext* ctx = device_->context();
    ctx->CopyResource(hist_staging_.Get(), hist_buf_.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(hist_staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return std::unexpected("Failed to map histogram staging buffer");
    }
    HistogramData data;
    const auto* raw = static_cast<const std::uint32_t*>(mapped.pData);
    std::memcpy(data.r.data(), raw + 0, 256 * sizeof(std::uint32_t));
    std::memcpy(data.g.data(), raw + 256, 256 * sizeof(std::uint32_t));
    std::memcpy(data.b.data(), raw + 512, 256 * sizeof(std::uint32_t));
    std::memcpy(data.y.data(), raw + 768, 256 * sizeof(std::uint32_t));
    ctx->Unmap(hist_staging_.Get(), 0);
    return data;
}

std::expected<AutocropRect, std::string> GpuScopes::detectAutocrop(
    const avs::FrameBuffer& frame, int mod_align, float black_threshold,
    const ColorimetryOverrides& overrides) {
    if (!ready_) {
        if (auto r = initialize(); !r.has_value()) {
            return std::unexpected(r.error());
        }
    }
    if (auto up = uploadFrameToGpuSlot(*device_, frame, overrides, false, upload_slot_);
        !up.has_value()) {
        return std::unexpected(up.error());
    }
    if (auto da = dispatchAnalyze(upload_slot_, ScopeMode::Histogram, black_threshold);
        !da.has_value()) {
        return std::unexpected(da.error());
    }
    return readAutocropBounds(upload_slot_.width, upload_slot_.height, mod_align);
}

}  // namespace avsprism::render
