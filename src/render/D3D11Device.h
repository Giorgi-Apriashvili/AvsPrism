#pragma once

#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace avsprism::render {

struct DisplayColorInfo {
    bool supports_hdr = false;
    int bits_per_color = 8;
    float min_luminance = 0.0f;
    float max_luminance = 250.0f;
    float max_full_frame_luminance = 250.0f;
};

class D3D11Device final {
public:
    [[nodiscard]] static std::expected<std::shared_ptr<D3D11Device>, std::string> create(
        bool prefer_warp = false);

    [[nodiscard]] ID3D11Device* device() const noexcept { return device_.Get(); }
    [[nodiscard]] ID3D11DeviceContext* context() const noexcept { return context_.Get(); }
    [[nodiscard]] IDXGIFactory6* factory() const noexcept { return factory_.Get(); }

    [[nodiscard]] const std::string& adapterName() const noexcept { return adapter_name_; }
    [[nodiscard]] bool isWarp() const noexcept { return is_warp_; }
    [[nodiscard]] bool allowTearing() const noexcept { return allow_tearing_; }
    [[nodiscard]] D3D_FEATURE_LEVEL featureLevel() const noexcept { return feature_level_; }

    [[nodiscard]] DisplayColorInfo queryDisplayColor(HWND hwnd) const;

    [[nodiscard]] static std::expected<Microsoft::WRL::ComPtr<ID3DBlob>, std::string> compileHlsl(
        std::string_view source, const char* entry_point, const char* profile);

private:
    D3D11Device() = default;

    Microsoft::WRL::ComPtr<IDXGIFactory6> factory_;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter_;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    D3D_FEATURE_LEVEL feature_level_ = D3D_FEATURE_LEVEL_11_0;
    std::string adapter_name_;
    bool is_warp_ = false;
    bool allow_tearing_ = false;
};

}  // namespace avsprism::render
