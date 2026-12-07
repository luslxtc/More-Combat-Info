#include "../runtime/d3d11_proxy.h"
#include "../runtime/overlay.h"

extern "C" HRESULT WINAPI MciCreateDeviceAndSwapChain(IDXGIAdapter* adapter,
    D3D_DRIVER_TYPE driverType, HMODULE software, UINT flags, const D3D_FEATURE_LEVEL* featureLevels,
    UINT featureLevelCount, UINT sdkVersion, const DXGI_SWAP_CHAIN_DESC* swapChainDesc,
    IDXGISwapChain** swapChain, ID3D11Device** device, D3D_FEATURE_LEVEL* selectedFeatureLevel,
    ID3D11DeviceContext** immediateContext) {
    const HRESULT result = ForwardD3D11CreateDeviceAndSwapChain(adapter, driverType, software, flags,
        featureLevels, featureLevelCount, sdkVersion, swapChainDesc, swapChain, device,
        selectedFeatureLevel, immediateContext);
    if (SUCCEEDED(result) && swapChain && *swapChain) {
        LabRuntime::Prototype::observeSwapChain(*swapChain);
    }
    return result;
}

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved) {
    UNREFERENCED_PARAMETER(module);
    UNREFERENCED_PARAMETER(reason);
    UNREFERENCED_PARAMETER(reserved);
    return TRUE;
}
