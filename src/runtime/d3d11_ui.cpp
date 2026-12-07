#include "d3d11_ui.h"
#include "../../libs/imgui/imgui.h"
#include "../../libs/imgui/backends/imgui_impl_dx11.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>

namespace {
struct ContextScope {
    ImGuiContext* previous;
    explicit ContextScope(ImGuiContext* own) : previous(ImGui::GetCurrentContext()) { ImGui::SetCurrentContext(own); }
    ~ContextScope() { ImGui::SetCurrentContext(previous); }
};
struct PredicationScope {
    ID3D11DeviceContext* context;
    Microsoft::WRL::ComPtr<ID3D11Predicate> previous;
    BOOL value=FALSE;
    explicit PredicationScope(ID3D11DeviceContext* device) : context(device) {
        context->GetPredication(&previous,&value);
        context->SetPredication(nullptr,FALSE);
    }
    ~PredicationScope() { context->SetPredication(previous.Get(),value); }
};
float clampDelta(LONGLONG ticks,LONGLONG frequency) noexcept {
    if(ticks<=0||frequency<=0)return 1.0f/60.0f;
    const auto seconds=static_cast<double>(ticks)/static_cast<double>(frequency);
    if(seconds<1.0/1000.0)return 1.0f/1000.0f;
    if(seconds>0.25)return 0.25f;
    return static_cast<float>(seconds);
}
float desiredFontPixels(UINT height) noexcept {
    if(!height)return 16.0f;
    return std::round(std::clamp(static_cast<float>(height)*(16.0f/900.0f),16.0f,64.0f));
}
void loadSystemUiFont(ImGuiIO& io,float sizePixels) {
    ImFontConfig font{};
    font.SizePixels=sizePixels;
    ImFont* loaded=nullptr;
    wchar_t windows[MAX_PATH]{};
    const auto count=GetWindowsDirectoryW(windows,MAX_PATH);
    if(count&&count<MAX_PATH){
        const std::wstring base=std::wstring(windows,count)+L"\\Fonts\\";
        static constexpr const wchar_t* candidates[]={L"segoeui.ttf",L"consola.ttf",L"arial.ttf"};
        for(const wchar_t* candidate:candidates){
            const auto path=base+candidate;
            if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES)continue;
            char utf8[MAX_PATH*3]{};
            if(WideCharToMultiByte(CP_UTF8,0,path.c_str(),-1,utf8,sizeof(utf8),nullptr,nullptr)<=0)continue;
            loaded=io.Fonts->AddFontFromFileTTF(utf8,sizePixels,&font,io.Fonts->GetGlyphRangesDefault());
            if(loaded)break;
        }
    }
    if(!loaded)io.Fonts->AddFontDefault(&font);
}
bool hasDrawWork(const ImDrawData* drawData) noexcept {
    if(!drawData||drawData->DisplaySize.x<=0.0f||drawData->DisplaySize.y<=0.0f)return false;
    if(drawData->TotalVtxCount>0)return true;
    for(int n=0;n<drawData->CmdListsCount;++n){
        const ImDrawList* list=drawData->CmdLists[n];
        for(int i=0;i<list->CmdBuffer.Size;++i)
            if(list->CmdBuffer[i].UserCallback!=nullptr)return true;
    }
    return false;
}
}
namespace LabRuntime {
DXGI_FORMAT resolveRenderTargetFormat(DXGI_FORMAT bufferFormat, DXGI_FORMAT swapFormat) noexcept {
    switch (bufferFormat) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return swapFormat == DXGI_FORMAT_B8G8R8A8_UNORM ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        return DXGI_FORMAT_B8G8R8X8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
        return DXGI_FORMAT_R32G32B32A32_FLOAT;
    default:
        return bufferFormat;
    }
}
HRESULT createRenderTargetViewForTexture(ID3D11Device* device, ID3D11Texture2D* buffer,
                                         DXGI_FORMAT swapFormat, ID3D11RenderTargetView** out) noexcept {
    if (!device || !buffer || !out) return E_INVALIDARG;
    D3D11_TEXTURE2D_DESC desc{};
    buffer->GetDesc(&desc);
    const DXGI_FORMAT resolved = resolveRenderTargetFormat(desc.Format, swapFormat);
    if (resolved == desc.Format)
        return device->CreateRenderTargetView(buffer, nullptr, out);
    D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
    rtvDesc.Format = resolved;
    rtvDesc.ViewDimension = desc.SampleDesc.Count > 1
        ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
    return device->CreateRenderTargetView(buffer, &rtvDesc, out);
}
D3D11Ui::~D3D11Ui() {
    assert(owner() && "Destroy UI session on its owner thread");
    shutdown();
}
bool D3D11Ui::owner() const noexcept { return !thread_ || thread_==GetCurrentThreadId(); }
bool D3D11Ui::adoptSerializedThread() noexcept {
    if(!initialized())return false;
    thread_=GetCurrentThreadId();return true;
}
bool D3D11Ui::createTarget() {
    if (!swap_ || !device_) return false;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> buffer;
    if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&buffer)))) return false;
    DXGI_SWAP_CHAIN_DESC swapDesc{};
    const DXGI_FORMAT swapFormat = SUCCEEDED(swap_->GetDesc(&swapDesc))
        ? swapDesc.BufferDesc.Format : DXGI_FORMAT_UNKNOWN;
    if (FAILED(createRenderTargetViewForTexture(device_.Get(), buffer.Get(), swapFormat,
            target_.ReleaseAndGetAddressOf())))
        return false;
    D3D11_TEXTURE2D_DESC desc{};buffer->GetDesc(&desc);
    bufferWidth_=desc.Width;bufferHeight_=desc.Height;return true;
}
bool D3D11Ui::initialize(HWND window, IDXGISwapChain* swapChain) {
    if (!owner()) return false;
    if (initialized()) return swap_==swapChain;
    if (!window || !swapChain || ImGui::GetCurrentContext()) return false;
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(&desc)) || desc.OutputWindow!=window) return false;
    thread_=GetCurrentThreadId(); swap_=swapChain;
    if (FAILED(swap_->GetDevice(IID_PPV_ARGS(&device_)))) { shutdown(); return false; }
    if (FAILED(device_->GetDeviceRemovedReason())) { shutdown(); return false; }
    device_->GetImmediateContext(&immediate_);
    if (!immediate_ || !createTarget()) { shutdown(); return false; }
    QueryPerformanceFrequency(&counterFrequency_);lastCounter_.QuadPart=0;
    IMGUI_CHECKVERSION();
    try {
        context_=ImGui::CreateContext();
        if (!context_) { shutdown(); return false; }
        auto& io=ImGui::GetIO();
        io.IniFilename=nullptr; io.LogFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        fontPixels_=desiredFontPixels(desc.BufferDesc.Height?desc.BufferDesc.Height:bufferHeight_);
        loadSystemUiFont(io,fontPixels_);

        dx11Ready_=ImGui_ImplDX11_Init(device_.Get(),immediate_.Get());
    } catch (...) { shutdown(); return false; }
    if (!dx11Ready_) { shutdown(); return false; }

    ImGui::SetCurrentContext(nullptr);
    return true;
}
bool D3D11Ui::render(LabUi::State& state) {
    if (!owner() || !initialized() || state.stopRequested) return false;
    if (FAILED(device_->GetDeviceRemovedReason())) { shutdown(); return false; }
    if (!target_ && !createTarget()) return false;

    DXGI_SWAP_CHAIN_DESC desc{};
    UINT width=bufferWidth_,height=bufferHeight_;
    if(SUCCEEDED(swap_->GetDesc(&desc))&&desc.BufferDesc.Width&&desc.BufferDesc.Height){
        width=desc.BufferDesc.Width;height=desc.BufferDesc.Height;
    }
    if(!width||!height)return true;
    LARGE_INTEGER counter{};QueryPerformanceCounter(&counter);
    const auto delta=clampDelta(lastCounter_.QuadPart?counter.QuadPart-lastCounter_.QuadPart:0,
        counterFrequency_.QuadPart);
    lastCounter_=counter;
    ContextScope current(context_);

    PredicationScope predication(immediate_.Get());
    framePredicated_=predication.previous!=nullptr;
    auto& io=ImGui::GetIO();
    io.DisplaySize=ImVec2(static_cast<float>(width),static_cast<float>(height));
    io.DisplayFramebufferScale=ImVec2(1.0f,1.0f);
    io.DeltaTime=delta;
    displayWidth_=width;displayHeight_=height;
    const float targetPixels=desiredFontPixels(height);
    if(std::fabs(targetPixels-fontPixels_)>=1.0f){
        ImGui_ImplDX11_InvalidateDeviceObjects();
        io.FontDefault=nullptr;
        io.Fonts->Clear();
        loadSystemUiFont(io,targetPixels);
        fontPixels_=targetPixels;
    }
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    LabUi::render(state); ImGui::Render();
    ImDrawData* drawData=ImGui::GetDrawData();
    if(!hasDrawWork(drawData))return true;
    ID3D11RenderTargetView* previous[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ID3D11DepthStencilView* depth=nullptr;
    Microsoft::WRL::ComPtr<ID3D11HullShader> hull;
    Microsoft::WRL::ComPtr<ID3D11DomainShader> domain;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> compute;
    ID3D11ClassInstance* hi[256]{},*di[256]{},*ci[256]{};
    UINT hn=256,dn=256,cn=256;
    immediate_->HSGetShader(&hull,hi,&hn);immediate_->DSGetShader(&domain,di,&dn);immediate_->CSGetShader(&compute,ci,&cn);
    immediate_->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,previous,&depth);
    auto restoreState=[&]() noexcept {
    immediate_->HSSetShader(hull.Get(),hi,hn);immediate_->DSSetShader(domain.Get(),di,dn);immediate_->CSSetShader(compute.Get(),ci,cn);
    for(UINT n=0;n<hn;n++)if(hi[n])hi[n]->Release();
    for(UINT n=0;n<dn;n++)if(di[n])di[n]->Release();
    for(UINT n=0;n<cn;n++)if(ci[n])ci[n]->Release();
    immediate_->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,previous,depth);
    for (auto* view:previous) if (view) view->Release();
    if (depth) depth->Release();
    };
    struct StateRestore {decltype(restoreState)& fn;~StateRestore(){fn();}} restore{restoreState};
    auto* target=target_.Get(); immediate_->OMSetRenderTargets(1,&target,nullptr);
    ImGui_ImplDX11_RenderDrawData(drawData);
    return true;
}
bool D3D11Ui::beforeResize() {
    if (!owner() || !initialized()) return false;
    target_.Reset(); return true;
}
bool D3D11Ui::afterResize() {
    if (!owner() || !initialized()) return false;
    target_.Reset(); return createTarget();
}
bool D3D11Ui::shutdown() {
    if (!owner()) return false;
    if (context_) {
        auto* previous=ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(context_);
        if (dx11Ready_) ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext(context_);
        ImGui::SetCurrentContext(previous==context_ ? nullptr : previous);
    }
    dx11Ready_=false; context_=nullptr;
    target_.Reset(); immediate_.Reset(); device_.Reset(); swap_ = nullptr;
    thread_=0;bufferWidth_=bufferHeight_=0;displayWidth_=displayHeight_=0;fontPixels_=0.0f;
    counterFrequency_.QuadPart=0;lastCounter_.QuadPart=0;
    return true;
}
}
