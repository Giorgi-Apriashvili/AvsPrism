#pragma once

#include "avs/FrameBuffer.h"
#include "render/Colorimetry.h"
#include "render/D3D11Device.h"
#include "render/PlaneTextureUploader.h"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace avsprism::render {

enum class ScopeMode : std::uint8_t {
    Histogram = 0,
    WaveformLuma = 1,
    RgbParade = 2,
    Vectorscope = 3,
};

struct ScopeImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba8;
};

struct HistogramData {
    std::array<std::uint32_t, 256> r{};
    std::array<std::uint32_t, 256> g{};
    std::array<std::uint32_t, 256> b{};
    std::array<std::uint32_t, 256> y{};
};

struct AutocropRect {
    int left = 0;
    int top = 0;
    int right = 0;   // pixels cropped from right edge
    int bottom = 0;  // pixels cropped from bottom edge
    int frame_width = 0;
    int frame_height = 0;
    bool valid = false;

    [[nodiscard]] int croppedWidth() const noexcept {
        return frame_width - left - right;
    }
    [[nodiscard]] int croppedHeight() const noexcept {
        return frame_height - top - bottom;
    }
    [[nodiscard]] std::string formatAvsCrop() const;
};

struct ScopeAnalysisResult {
    ScopeImage image;
    AutocropRect autocrop;
};

class GpuScopes final {
public:
    explicit GpuScopes(std::shared_ptr<D3D11Device> device);
    ~GpuScopes();

    GpuScopes(const GpuScopes&) = delete;
    GpuScopes& operator=(const GpuScopes&) = delete;

    [[nodiscard]] std::expected<void, std::string> initialize();

    [[nodiscard]] std::expected<ScopeAnalysisResult, std::string> computeScope(
        const avs::FrameBuffer& frame, ScopeMode mode, const ColorimetryOverrides& overrides = {},
        int mod_align = 2, float black_threshold = 0.06f);

    [[nodiscard]] std::expected<HistogramData, std::string> readLastHistogram();

    [[nodiscard]] std::expected<AutocropRect, std::string> detectAutocrop(
        const avs::FrameBuffer& frame, int mod_align = 2, float black_threshold = 0.06f,
        const ColorimetryOverrides& overrides = {});

private:
    [[nodiscard]] std::expected<void, std::string> dispatchAnalyze(
        const UploadedFrameSlot& slot, ScopeMode mode, float black_threshold);
    [[nodiscard]] std::expected<AutocropRect, std::string> readAutocropBounds(
        int frame_w, int frame_h, int mod_align);

    std::shared_ptr<D3D11Device> device_;
    UploadedFrameSlot upload_slot_;

    Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs_analyze_;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs_render_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_frame_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_scope_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> samp_linear_;

    Microsoft::WRL::ComPtr<ID3D11Buffer> hist_buf_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> hist_uav_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> hist_srv_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> hist_staging_;

    Microsoft::WRL::ComPtr<ID3D11Buffer> grid_buf_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> grid_uav_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> grid_srv_;

    Microsoft::WRL::ComPtr<ID3D11Buffer> bounds_buf_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> bounds_uav_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> bounds_staging_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> out_tex_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> out_uav_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> out_staging_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> dummy_tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> dummy_srv_;
    bool ready_ = false;
};

}  // namespace avsprism::render
