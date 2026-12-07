#include "d3d11_proxy.h"
#include <d3d11on12.h>
#include <cwchar>

namespace {
struct Exports {
    PFN_D3D11_CREATE_DEVICE create;
    PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN createWithSwapChain;
    PFN_D3D11ON12_CREATE_DEVICE createOn12;
};

INIT_ONCE exportsOnce = INIT_ONCE_STATIC_INIT;
constexpr HRESULT missingExport = HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);

BOOL CALLBACK bindExports(PINIT_ONCE, PVOID, PVOID* context) noexcept {
    wchar_t path[MAX_PATH];
    constexpr wchar_t filename[] = L"\\d3d11.dll";
    const UINT directoryLength = GetSystemDirectoryW(path, ARRAYSIZE(path));
    if (!directoryLength || directoryLength > ARRAYSIZE(path) - ARRAYSIZE(filename)) {
        return FALSE;
    }
    std::wmemcpy(path + directoryLength, filename, ARRAYSIZE(filename));

    const HMODULE dll = LoadLibraryW(path);
    if (!dll) {
        return FALSE;
    }
    const Exports resolved{
        reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(dll, "D3D11CreateDevice")),
        reinterpret_cast<PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN>(GetProcAddress(dll, "D3D11CreateDeviceAndSwapChain")),
        reinterpret_cast<PFN_D3D11ON12_CREATE_DEVICE>(GetProcAddress(dll, "D3D11On12CreateDevice"))
    };
    if (!resolved.create || !resolved.createWithSwapChain) {
        FreeLibrary(dll);
        return FALSE;
    }

    static Exports exports{};
    exports = resolved;
    *context = &exports;
    return TRUE;
}

const Exports* systemExports() noexcept {
    void* context = nullptr;
    if (!InitOnceExecuteOnce(&exportsOnce, bindExports, nullptr, &context)) {
        return nullptr;
    }
    return static_cast<const Exports*>(context);
}
}

extern "C" HRESULT WINAPI ForwardD3D11CreateDevice(IDXGIAdapter* adapter, D3D_DRIVER_TYPE driverType,
    HMODULE software, UINT flags, const D3D_FEATURE_LEVEL* featureLevels, UINT featureLevelCount,
    UINT sdkVersion, ID3D11Device** device, D3D_FEATURE_LEVEL* selectedFeatureLevel,
    ID3D11DeviceContext** immediateContext) {
    const auto* exports = systemExports();
    return exports ? exports->create(adapter, driverType, software, flags, featureLevels,
        featureLevelCount, sdkVersion, device, selectedFeatureLevel, immediateContext) : missingExport;
}

extern "C" HRESULT WINAPI ForwardD3D11CreateDeviceAndSwapChain(IDXGIAdapter* adapter,
    D3D_DRIVER_TYPE driverType, HMODULE software, UINT flags, const D3D_FEATURE_LEVEL* featureLevels,
    UINT featureLevelCount, UINT sdkVersion, const DXGI_SWAP_CHAIN_DESC* swapChainDesc,
    IDXGISwapChain** swapChain, ID3D11Device** device, D3D_FEATURE_LEVEL* selectedFeatureLevel,
    ID3D11DeviceContext** immediateContext) {
    const auto* exports = systemExports();
    return exports ? exports->createWithSwapChain(adapter, driverType, software, flags,
        featureLevels, featureLevelCount, sdkVersion, swapChainDesc, swapChain, device,
        selectedFeatureLevel, immediateContext) : missingExport;
}

extern "C" HRESULT WINAPI ForwardD3D11On12CreateDevice(IUnknown* d3d12Device, UINT flags,
    const D3D_FEATURE_LEVEL* featureLevels, UINT featureLevelCount, IUnknown* const* commandQueues,
    UINT commandQueueCount, UINT nodeMask, ID3D11Device** device, ID3D11DeviceContext** immediateContext,
    D3D_FEATURE_LEVEL* selectedFeatureLevel) {
    const auto* exports = systemExports();
    return exports && exports->createOn12 ? exports->createOn12(d3d12Device, flags, featureLevels,
        featureLevelCount, commandQueues, commandQueueCount, nodeMask, device, immediateContext,
        selectedFeatureLevel) : missingExport;
}
