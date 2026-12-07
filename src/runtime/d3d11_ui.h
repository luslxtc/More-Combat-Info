#pragma once
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include "../more_combat_info/ui.h"
struct ImGuiContext;

namespace LabRuntime {
DXGI_FORMAT resolveRenderTargetFormat(DXGI_FORMAT bufferFormat, DXGI_FORMAT swapFormat = DXGI_FORMAT_UNKNOWN) noexcept;
HRESULT createRenderTargetViewForTexture(ID3D11Device* device, ID3D11Texture2D* buffer,
                                         DXGI_FORMAT swapFormat, ID3D11RenderTargetView** out) noexcept;

class D3D11Ui final {
public:
    D3D11Ui() = default;
    ~D3D11Ui();
    D3D11Ui(const D3D11Ui&) = delete;
    D3D11Ui& operator=(const D3D11Ui&) = delete;
    bool initialize(HWND window, IDXGISwapChain* swapChain);

    bool adoptSerializedThread() noexcept;
    bool render(LabUi::State& state);
    bool beforeResize();

    void releaseRenderTarget() noexcept { target_.Reset(); }
    bool afterResize();
    bool shutdown();
    bool initialized() const noexcept { return context_ != nullptr && dx11Ready_; }
    bool hasRenderTarget() const noexcept { return target_ != nullptr; }
    bool frameWasPredicated() const noexcept { return framePredicated_; }

    UINT displayWidth() const noexcept { return displayWidth_; }
    UINT displayHeight() const noexcept { return displayHeight_; }
private:
    bool owner() const noexcept;
    bool createTarget();
    DWORD thread_ = 0;
    ImGuiContext* context_ = nullptr;
    bool dx11Ready_ = false;
    bool framePredicated_ = false;
    UINT bufferWidth_ = 0, bufferHeight_ = 0;
    UINT displayWidth_ = 0, displayHeight_ = 0;
    float fontPixels_ = 0.0f;
    LARGE_INTEGER counterFrequency_{};
    LARGE_INTEGER lastCounter_{};
    IDXGISwapChain* swap_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> immediate_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
};
}
