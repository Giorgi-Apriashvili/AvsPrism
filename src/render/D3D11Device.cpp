#include "render/D3D11Device.h"

#include <d3dcompiler.h>

#include <format>

namespace avsprism::render {

namespace {

std::string wideToUtf8(const wchar_t* wstr) {
    if (wstr == nullptr || *wstr == L'\0') {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

}  // namespace

std::expected<std::shared_ptr<D3D11Device>, std::string> D3D11Device::create(bool prefer_warp) {
    auto inst = std::shared_ptr<D3D11Device>(new D3D11Device());

    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&inst->factory_));
    if (FAILED(hr)) {
        return std::unexpected(std::format("CreateDXGIFactory2 failed (0x{:08X})",
                                           static_cast<unsigned long>(hr)));
    }

    BOOL tearing_supported = FALSE;
    if (SUCCEEDED(inst->factory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                      &tearing_supported,
                                                      sizeof(tearing_supported)))) {
        inst->allow_tearing_ = (tearing_supported != FALSE);
    }

    const UINT create_flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
    };

    if (!prefer_warp) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> hw_adapter;
        if (SUCCEEDED(inst->factory_->EnumAdapterByGpuPreference(
                0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&hw_adapter)))) {
            DXGI_ADAPTER_DESC1 desc{};
            hw_adapter->GetDesc1(&desc);
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
                hr = D3D11CreateDevice(hw_adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                       create_flags, levels, static_cast<UINT>(std::size(levels)),
                                       D3D11_SDK_VERSION, &inst->device_, &inst->feature_level_,
                                       &inst->context_);
                if (SUCCEEDED(hr)) {
                    inst->adapter_ = hw_adapter;
                    inst->adapter_name_ = wideToUtf8(desc.Description);
                    inst->is_warp_ = false;
                    return inst;
                }
            }
        }
    }

    // Fallback or explicit WARP software rasterizer (also used by headless GPU tests).
    hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, create_flags, levels,
                           static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &inst->device_,
                           &inst->feature_level_, &inst->context_);
    if (FAILED(hr)) {
        return std::unexpected(std::format("D3D11CreateDevice failed (0x{:08X})",
                                           static_cast<unsigned long>(hr)));
    }

    inst->adapter_name_ = "Microsoft Basic Render Driver (WARP)";
    inst->is_warp_ = true;

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_dev;
    if (SUCCEEDED(inst->device_.As(&dxgi_dev))) {
        Microsoft::WRL::ComPtr<IDXGIAdapter> base_adapter;
        if (SUCCEEDED(dxgi_dev->GetAdapter(&base_adapter))) {
            (void)base_adapter.As(&inst->adapter_);
        }
    }
    return inst;
}

DisplayColorInfo D3D11Device::queryDisplayColor(HWND hwnd) const {
    DisplayColorInfo info;
    if (!adapter_ || hwnd == nullptr) {
        return info;
    }

    const HMONITOR target_mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    for (UINT i = 0;; ++i) {
        Microsoft::WRL::ComPtr<IDXGIOutput> output;
        if (adapter_->EnumOutputs(i, &output) == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        Microsoft::WRL::ComPtr<IDXGIOutput6> output6;
        if (FAILED(output.As(&output6))) {
            continue;
        }
        DXGI_OUTPUT_DESC1 desc{};
        if (FAILED(output6->GetDesc1(&desc))) {
            continue;
        }
        if (desc.Monitor == target_mon) {
            info.supports_hdr = (desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);
            info.bits_per_color = static_cast<int>(desc.BitsPerColor);
            info.min_luminance = desc.MinLuminance;
            info.max_luminance = desc.MaxLuminance > 0.0f ? desc.MaxLuminance : 250.0f;
            info.max_full_frame_luminance =
                desc.MaxFullFrameLuminance > 0.0f ? desc.MaxFullFrameLuminance : 250.0f;
            return info;
        }
    }
    return info;
}

std::expected<Microsoft::WRL::ComPtr<ID3DBlob>, std::string> D3D11Device::compileHlsl(
    std::string_view source, const char* entry_point, const char* profile) {
    Microsoft::WRL::ComPtr<ID3DBlob> bytecode;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;

    const HRESULT hr = D3DCompile(source.data(), source.size(), "AvsPrismShader", nullptr, nullptr,
                                  entry_point, profile, flags, 0, &bytecode, &errors);
    if (FAILED(hr)) {
        std::string msg = std::format("HLSL compile failed for {} ({}) (0x{:08X})", entry_point,
                                      profile, static_cast<unsigned long>(hr));
        if (errors && errors->GetBufferSize() > 0) {
            msg += ": ";
            msg.append(static_cast<const char*>(errors->GetBufferPointer()),
                       errors->GetBufferSize());
        }
        return std::unexpected(std::move(msg));
    }
    return bytecode;
}

}  // namespace avsprism::render
