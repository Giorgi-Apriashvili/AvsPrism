#pragma once

#include "avs/FrameBuffer.h"
#include "render/Colorimetry.h"
#include "render/D3D11Device.h"
#include "render/PlaneTextureUploader.h"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace avsprism::render {

enum class CropEdge : std::uint8_t {
    None = 0,
    Left = 1,
    Top = 2,
    Right = 3,
    Bottom = 4,
    TopLeft = 5,
    TopRight = 6,
    BottomLeft = 7,
    BottomRight = 8,
};

enum class SplitOrientation : std::uint8_t {
    Vertical = 0,    // Left = A | Right = B
    Horizontal = 1,  // Top = A / Bottom = B
};

struct CropOverlayState {
    bool enabled = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    CropEdge highlight_edge = CropEdge::None;
    bool dragging = false;

    bool operator==(const CropOverlayState&) const noexcept = default;
};

struct ViewportState {
    bool fit_to_window = true;
    float zoom = 1.0f;
    float pan_x = 0.0f;
    float pan_y = 0.0f;
    CompareMode compare_mode = CompareMode::Single;
    SplitOrientation split_orientation = SplitOrientation::Vertical;
    float split_pos = 0.5f;
    float split_handle_pos = 0.5f;
    bool split_swap = false;
    bool split_hovered = false;
    bool split_dragging = false;
    float diff_gain = 8.0f;
    float dpi_scale = 1.0f;
    bool show_pixel_grid = true;
    bool flip_horizontal = false;
    bool flip_vertical = false;
    ColorimetryOverrides colorimetry;
    CropOverlayState crop_overlay;
};

class D3D11VideoRenderer final {
public:
    explicit D3D11VideoRenderer(std::shared_ptr<D3D11Device> device);
    ~D3D11VideoRenderer();

    D3D11VideoRenderer(const D3D11VideoRenderer&) = delete;
    D3D11VideoRenderer& operator=(const D3D11VideoRenderer&) = delete;

    [[nodiscard]] std::expected<void, std::string> initializePipeline();
    [[nodiscard]] std::expected<void, std::string> attachToHwnd(HWND hwnd, int width, int height);
    [[nodiscard]] std::expected<void, std::string> resize(int width, int height);

    [[nodiscard]] std::expected<void, std::string> uploadPrimaryFrame(
        const avs::FrameBuffer& frame);
    void clearPrimaryFrame();
    [[nodiscard]] std::expected<void, std::string> uploadCompareFrame(
        const avs::FrameBuffer& frame);
    void clearCompareFrame();

    void setViewportState(const ViewportState& state) noexcept { state_ = state; }
    [[nodiscard]] const ViewportState& viewportState() const noexcept { return state_; }
    [[nodiscard]] const DisplayColorInfo& displayColor() const noexcept { return display_color_; }
    [[nodiscard]] bool isHdrOutputActive() const noexcept { return hdr_swapchain_active_; }
    [[nodiscard]] float effectiveZoom(int viewport_w, int viewport_h) const noexcept;

    [[nodiscard]] std::expected<void, std::string> renderAndPresent(bool vsync = true);
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> renderOffscreenRgba8(
        int width, int height);
    [[nodiscard]] std::expected<std::vector<std::uint16_t>, std::string> renderOffscreenRgba16(
        int width, int height);

    [[nodiscard]] std::optional<std::pair<int, int>> screenToImagePixel(
        double sx, double sy, int viewport_w, int viewport_h) const noexcept;
    [[nodiscard]] std::optional<std::pair<double, double>> screenToImageCoordClamped(
        double sx, double sy, int viewport_w, int viewport_h) const noexcept;

    [[nodiscard]] ID3D11ShaderResourceView* primaryPlaneSrv(int plane_index) const noexcept;

private:
    [[nodiscard]] std::expected<void, std::string> createSwapChainRtv();
    void syncSwapChainColorSpace(bool want_hdr10);
    void drawIntoTarget(ID3D11RenderTargetView* rtv, int target_w, int target_h);
    void computeViewportUv(int target_w, int target_h, std::array<float, 4>& out_uv,
                           float& out_zoom) const noexcept;

    std::shared_ptr<D3D11Device> device_;
    HWND hwnd_ = nullptr;
    DisplayColorInfo display_color_;
    bool swapchain_is_10bit_ = false;
    bool hdr_swapchain_active_ = false;
    int swap_w_ = 0;
    int swap_h_ = 0;

    Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_chain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> backbuffer_rtv_;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_a_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_b_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> samp_point_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> samp_linear_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rast_state_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> dummy_tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> dummy_srv_;

    UploadedFrameSlot slot_a_;
    UploadedFrameSlot slot_b_;
    ViewportState state_;
    bool pipeline_ready_ = false;
};

}  // namespace avsprism::render
