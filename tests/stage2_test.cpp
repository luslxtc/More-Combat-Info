#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include "../src/runtime/d3d11_ui.h"
#include "../libs/imgui/imgui.h"
#include "../libs/imgui/imgui_internal.h"

namespace Test {
int checks=0, failures=0;
void check(bool ok,const char* label) { ++checks; if (!ok) { ++failures; std::printf("FAIL: %s\n",label); } }
std::atomic<int> loads{0}, frees{0}, forwards{0};
int loadMode=0;
int directoryMode=0;
HRESULT swapResult=S_FALSE;
IDXGISwapChain* swapOutput=nullptr;
IDXGISwapChain* observedSwapChain=nullptr;
int observations=0;
UINT WINAPI systemDirectory(LPWSTR p,UINT size) {
    if (directoryMode==1) return 0;
    if (directoryMode==2) return MAX_PATH;
    if (directoryMode==3) { for (UINT i=0;i<250;++i) p[i]='A'; p[250]=0; return 250; }
    return wcscpy_s(p,size,L"C:\\Windows\\System32")==0 ? 19:0;
}
HMODULE WINAPI load(LPCWSTR p) {
    ++loads; check(std::wstring(p)==L"C:\\Windows\\System32\\d3d11.dll","absolute system path");
    return loadMode==0 ? nullptr:reinterpret_cast<HMODULE>(0x1234);
}
BOOL WINAPI freeModule(HMODULE) { ++frees; return TRUE; }
HRESULT WINAPI device(IDXGIAdapter*,D3D_DRIVER_TYPE,HMODULE,UINT,const D3D_FEATURE_LEVEL*,UINT,UINT,
    ID3D11Device**,D3D_FEATURE_LEVEL*,ID3D11DeviceContext**) { ++forwards; return S_FALSE; }
HRESULT WINAPI swap(IDXGIAdapter*,D3D_DRIVER_TYPE,HMODULE,UINT,const D3D_FEATURE_LEVEL*,UINT,UINT,
    const DXGI_SWAP_CHAIN_DESC*,IDXGISwapChain** output,ID3D11Device**,D3D_FEATURE_LEVEL*,ID3D11DeviceContext**) {
    ++forwards;
    if (output) *output=swapOutput;
    return swapResult;
}
HRESULT WINAPI on12(IUnknown*,UINT,const D3D_FEATURE_LEVEL*,UINT,IUnknown* const*,UINT,UINT,
    ID3D11Device**,ID3D11DeviceContext**,D3D_FEATURE_LEVEL*) { ++forwards; return S_FALSE; }
FARPROC WINAPI proc(HMODULE,LPCSTR name) {
    if (loadMode==1) return nullptr;
    if (!std::strcmp(name,"D3D11CreateDevice")) return reinterpret_cast<FARPROC>(device);
    if (!std::strcmp(name,"D3D11CreateDeviceAndSwapChain")) return reinterpret_cast<FARPROC>(swap);
    if (!std::strcmp(name,"D3D11On12CreateDevice") && loadMode!=2) return reinterpret_cast<FARPROC>(on12);
    return nullptr;
}
}
namespace LabRuntime::Prototype {
void recordObservedSwapChain(IDXGISwapChain* swapChain) noexcept {
    Test::observedSwapChain=swapChain;
    ++Test::observations;
}
}

#define GetSystemDirectoryW Test::systemDirectory
#define LoadLibraryW Test::load
#define FreeLibrary Test::freeModule
#define GetProcAddress Test::proc
#include "../src/runtime/d3d11_proxy.cpp"
#undef GetSystemDirectoryW
#undef LoadLibraryW
#undef FreeLibrary
#undef GetProcAddress
#define observeSwapChain recordObservedSwapChain
#include "../src/more_combat_info/entry.cpp"
#undef observeSwapChain

namespace Test {
void proxyTests() {
    auto call=[] { return ForwardD3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_NULL,nullptr,0,nullptr,0,0,nullptr,nullptr,nullptr); };
    auto callSwap=[](IDXGISwapChain** output) {
        return MciCreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_NULL,nullptr,0,nullptr,0,0,
            nullptr,output,nullptr,nullptr,nullptr);
    };
    for (directoryMode=1;directoryMode<=3;++directoryMode)
        check(FAILED(call()) && loads==0,"bad system path rejected before loading");
    directoryMode=0;
    check(FAILED(call()) && loads==1,"load failure returned");
    loadMode=1; check(FAILED(call()) && frees==1,"incomplete exports release failed module");
    loadMode=2; check(call()==S_FALSE && loads==3,"initialization retries then succeeds");
    check(ForwardD3D11On12CreateDevice(nullptr,0,nullptr,0,nullptr,0,0,nullptr,nullptr,nullptr)==
        HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND),"optional On12 absence reported");
    check(callSwap(nullptr)==S_FALSE && observations==0,"swap forwarding without an output parameter");
    std::thread a([&]{for(int i=0;i<30;++i)call();}),b([&]{for(int i=0;i<30;++i)call();}); a.join(); b.join();
    check(loads==3 && forwards==62,"concurrent exports reuse one successful load");
    IDXGISwapChain* output=nullptr;
    check(callSwap(&output)==S_FALSE && output==nullptr && observations==0,"empty swap output is ignored");

    swapOutput=reinterpret_cast<IDXGISwapChain*>(&swapOutput);
    swapResult=E_FAIL;
    check(callSwap(&output)==E_FAIL && observations==0,"failed system swap creation is not observed");
    swapResult=S_OK;
    check(ForwardD3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_NULL,nullptr,0,nullptr,0,0,
        nullptr,&output,nullptr,nullptr,nullptr)==S_OK && output==swapOutput && observations==0,
        "system forwarding has no HUD side effects");
    output=nullptr;
    check(callSwap(&output)==S_OK && output==swapOutput && observedSwapChain==output && observations==1,
        "successful system swap creation is observed once");

    InitOnceInitialize(&exportsOnce); loadMode=3;
    check(ForwardD3D11On12CreateDevice(nullptr,0,nullptr,0,nullptr,0,0,nullptr,nullptr,nullptr)==S_FALSE,"On12 forwards when available");
    const int before=loads;
    check(DllMain(nullptr,DLL_PROCESS_ATTACH,nullptr) && DllMain(nullptr,DLL_PROCESS_DETACH,nullptr) && loads==before,"loader entry does no initialization/cleanup work");
}
struct Host {
    LabRuntime::D3D11Ui ui;
    LabUi::State state;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swap;
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    void resize(UINT w,UINT h) {
        if (!ui.initialized() || !w || !h) return;
        ui.beforeResize(); context->OMSetRenderTargets(0,nullptr,nullptr);
        const auto result=swap->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0);
        check(SUCCEEDED(result) && ui.afterResize(),"back-buffer resize and recovery");
    }
};
LRESULT CALLBACK window(HWND h,UINT msg,WPARAM key,LPARAM data) {
    auto* host=reinterpret_cast<Host*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (msg==WM_NCCREATE) { host=static_cast<Host*>(reinterpret_cast<CREATESTRUCTW*>(data)->lpCreateParams);
        SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(host)); }
    if (host) {
        if (msg==WM_CLOSE) { LabUi::requestStop(host->state); return 0; }
        if (msg==WM_SIZE && key!=SIZE_MINIMIZED) host->resize(LOWORD(data),HIWORD(data));
    }
    return DefWindowProcW(h,msg,key,data);
}
void uiTests(bool show) {
    LabUi::State local;
    local.readOnly.display.onlyInVats=false;
    ImGui::CreateContext(); auto& io=ImGui::GetIO(); io.IniFilename=nullptr; io.LogFilename=nullptr;
    io.DisplaySize=ImVec2(800,600); io.DeltaTime=1.0f/60; io.Fonts->AddFontDefault(); io.Fonts->Build();
    ImGui::NewFrame(); LabUi::render(local); ImGui::Render();
    ImGui::NewFrame(); LabUi::render(local); ImGui::Render();
    check(ImGui::FindWindowByName("##MoreCombatInfoHUD") && ImGui::GetDrawData()->CmdListsCount>0,"MCI read-only HUD render");
    check(ImGui::FindWindowByName("More Combat Info - Settings")==nullptr,"MCI settings window removed");
    local.readOnly.display.enabled=false;
    ImGui::NewFrame(); LabUi::render(local); ImGui::Render();
    check(ImGui::GetDrawData()->CmdListsCount==0,"disabled product emits no HUD draw calls");
    LabUi::requestStop(local);
    local.readOnly.display.enabled=true;
    ImGui::NewFrame(); LabUi::render(local); ImGui::Render();
    check(local.stopRequested && ImGui::GetDrawData()->CmdListsCount==0,"configuration cannot restart a stopped HUD");
    ImGui::DestroyContext();
    Host host;
    host.state.readOnly.display.onlyInVats=false;
    WNDCLASSW wc{}; wc.lpfnWndProc=window; wc.hInstance=GetModuleHandleW(nullptr); wc.lpszClassName=L"Fallout76LabOfflineHost";
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    check(RegisterClassW(&wc)!=0,"standalone window class");
    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,L"MoreCombatInfo offline UI host",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,800,600,nullptr,nullptr,wc.hInstance,&host);
    check(hwnd!=nullptr,"standalone hidden window"); if (!hwnd) return;
    DXGI_SWAP_CHAIN_DESC desc{}; desc.BufferCount=2; desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.OutputWindow=hwnd; desc.SampleDesc.Count=1; desc.Windowed=TRUE;
    const auto hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&desc,&host.swap,&host.device,nullptr,&host.context);
    check(SUCCEEDED(hr),"system D3D11 WARP device");
    if (SUCCEEDED(hr)) {
        wchar_t modulePath[MAX_PATH]{},systemPath[MAX_PATH]{};
        GetModuleFileNameW(GetModuleHandleW(L"d3d11.dll"),modulePath,MAX_PATH);
        GetSystemDirectoryW(systemPath,MAX_PATH); wcscat_s(systemPath,L"\\d3d11.dll");
        check(_wcsicmp(modulePath,systemPath)==0,"host loaded system D3D11, not project DLL");
        const auto wndproc=GetWindowLongPtrW(hwnd,GWLP_WNDPROC);
        check(!host.ui.initialize(nullptr,host.swap.Get()) && !host.ui.initialize(hwnd,nullptr),"invalid initialization fails cleanly");
        ImGui::CreateContext(); check(!host.ui.initialize(hwnd,host.swap.Get()),"foreign ImGui context preserved"); ImGui::DestroyContext();
        check(host.ui.initialize(hwnd,host.swap.Get()),"explicit UI initialization");
        check(host.ui.initialize(hwnd,host.swap.Get()),"duplicate initialization is idempotent");
        check(GetWindowLongPtrW(hwnd,GWLP_WNDPROC)==wndproc,"UI never subclasses window");
        check(ImGui::GetCurrentContext()==nullptr && host.ui.hasRenderTarget(),"owned context and render target");
        check(host.ui.render(host.state),"real DX11 ImGui render");
        check(host.ui.displayWidth()>0&&host.ui.displayHeight()>0,"swap-chain display size captured without a win32 backend");
        host.swap->Present(0,0);
        bool wrongThread=true; std::thread thread([&]{wrongThread=host.ui.render(host.state);}); thread.join();
        check(!wrongThread,"foreign thread render refused");
        check(GetWindowLongPtrW(hwnd,GWLP_WNDPROC)==wndproc,"no message handler or window subclass is installed");
        host.resize(640,480); check(host.ui.render(host.state),"render after resize");
        check(host.ui.beforeResize(),"release target before failed resize");
        const auto invalid=host.swap->ResizeBuffers(0,640,480,DXGI_FORMAT_UNKNOWN,0x80000000U);
        check(FAILED(invalid) && host.ui.afterResize() && host.ui.render(host.state),"recover after failed ResizeBuffers");
        if (show) {
            ShowWindow(hwnd,SW_SHOW); MSG msg{};
            while (!host.state.stopRequested) {
                while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
                host.ui.render(host.state); if (FAILED(host.swap->Present(1,0))) break;
            }
        }
        LabUi::requestStop(host.state); check(!host.ui.render(host.state),"stopped session skips rendering");
        check(host.ui.shutdown() && host.ui.shutdown() && !host.ui.initialized() && !host.ui.hasRenderTarget(),"idempotent complete UI shutdown");
        check(ImGui::GetCurrentContext()==nullptr && GetWindowLongPtrW(hwnd,GWLP_WNDPROC)==wndproc,"context and input state restored");
        check(host.ui.initialize(hwnd,host.swap.Get()) && host.ui.shutdown(),"reinitialize after shutdown");
        for (const auto fmt : {DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_TYPELESS,
                               DXGI_FORMAT_R10G10B10A2_TYPELESS, DXGI_FORMAT_R16G16B16A16_TYPELESS}) {
            D3D11_TEXTURE2D_DESC texDesc{};
            texDesc.Width = 64; texDesc.Height = 64; texDesc.MipLevels = 1; texDesc.ArraySize = 1;
            texDesc.Format = fmt; texDesc.SampleDesc.Count = 1;
            texDesc.Usage = D3D11_USAGE_DEFAULT;
            texDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> typelessTex;
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> nullRtv, mappedRtv;
            check(SUCCEEDED(host.device->CreateTexture2D(&texDesc, nullptr, &typelessTex)), "create typeless backbuffer fixture");
            check(FAILED(host.device->CreateRenderTargetView(typelessTex.Get(), nullptr, &nullRtv)), "raw nullptr RTV fails on typeless texture");
            check(SUCCEEDED(LabRuntime::createRenderTargetViewForTexture(host.device.Get(), typelessTex.Get(), DXGI_FORMAT_UNKNOWN, &mappedRtv)) && mappedRtv != nullptr,
                "mapped RTV succeeds on typeless backbuffer");
        }
    }
    host.ui.shutdown(); host.context.Reset(); host.device.Reset(); host.swap.Reset();
    DestroyWindow(hwnd); UnregisterClassW(wc.lpszClassName,wc.hInstance);
}
}
int main(int argc,char** argv) {
    Test::proxyTests();
    Test::uiTests(argc==2 && !std::strcmp(argv[1],"--show"));
    std::printf("%d checks, %d failures; mock D3D11 proxy; standalone WARP UI; no game process\n",Test::checks,Test::failures);
    return Test::failures ? 1:0;
}
