#define NOMINMAX
#include "d3d11_ui.h"
#include "overlay.h"
#include "frontend.h"
#include "object_hooks.h"
#include "sync.h"
#include <atomic>
#include <cstdio>
#include <dxgi1_4.h>
#include <mutex>

namespace LabRuntime::Prototype {
namespace {
using Present=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT);
using Present1=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*,UINT,UINT,const DXGI_PRESENT_PARAMETERS*);
using Fullscreen=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*,BOOL,IDXGIOutput*);
using Resize=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT,UINT,DXGI_FORMAT,UINT);
using Resize1=HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*,UINT,UINT,UINT,DXGI_FORMAT,UINT,const UINT*,IUnknown* const*);
#define FORWARD_PRESENT(chain) ObjectHooks::original<Present>(chain,8)
#define FORWARD_FULLSCREEN(chain) ObjectHooks::original<Fullscreen>(chain,10)
#define FORWARD_PRESENT1(chain) ObjectHooks::original<Present1>(chain,22)
#define FORWARD_RESIZE(chain) ObjectHooks::original<Resize>(chain,13)
#define FORWARD_RESIZE1(chain) ObjectHooks::original<Resize1>(chain,39)
thread_local bool presenting=false;
struct PresentationScope { bool outer=!presenting;PresentationScope(){presenting=true;}~PresentationScope(){if(outer)presenting=false;} };
struct Runtime {
    LabSync::Mutex graphics;
    bool configured=false,enabled=false,installed=false,initialized=false,stopped=false,testing=false;
    DWORD renderThread=0;
    HWND window=nullptr;
    ULONGLONG calls=0,present1Calls=0,frames=0,handoffs=0,chains=0,predicated=0,ignored=0,initFailures=0,retryAt=0;
    HRESULT lastResult=S_OK;
    UINT lastFlags=0;
    IDXGISwapChain* chain=nullptr;
    IUnknown* chainIdentity=nullptr;
    D3D11Ui ui;
    LabUi::State state;
};

Runtime& runtime(){static auto* instance=new Runtime;return *instance;}

void trace(Runtime& r,const char* event,IDXGISwapChain* candidate=nullptr) noexcept {
    char line[1024]{};
    const int length=_snprintf_s(line,sizeof(line),_TRUNCATE,
        "tick=%llu event=%s tid=%lu owner=%lu chain=%p candidate=%p window=%p calls=%llu present1=%llu frames=%llu handoffs=%llu chains=%llu predicated=%llu ignored=%llu initFailures=%llu initialized=%d stopped=%d flags=%u hr=%08lX\r\n",
        GetTickCount64(),event,GetCurrentThreadId(),r.renderThread,static_cast<void*>(r.chain),static_cast<void*>(candidate),reinterpret_cast<void*>(r.window),
        r.calls,r.present1Calls,r.frames,r.handoffs,r.chains,r.predicated,r.ignored,r.initFailures,
        r.initialized?1:0,r.state.stopRequested?1:0,r.lastFlags,static_cast<unsigned long>(r.lastResult));
    if(length<=0)return;
    Frontend::trace(line,static_cast<std::size_t>(length));
}
void unavailable(Runtime& r){
    if(r.ui.initialized())r.ui.adoptSerializedThread();
    r.ui.shutdown();r.initialized=false;r.renderThread=0;r.retryAt=GetTickCount64()+1000;
}
void stop(Runtime& r){
    if(r.stopped)return;
    r.stopped=true;
    Frontend::stop();
    if(r.ui.initialized())r.ui.adoptSerializedThread();
    r.ui.shutdown();r.initialized=false;r.renderThread=0;trace(r,"stop");
    ObjectHooks::stopObservation();r.chain=nullptr;r.chainIdentity=nullptr;

}
void onSwapDestroyed(IUnknown* identity) noexcept {
    auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);
    if(identity&&identity==r.chainIdentity){
        unavailable(r);
        r.chain=nullptr;
        r.chainIdentity=nullptr;
        trace(r,"chain-destroyed");
    }
}
void frame(IDXGISwapChain* chain,UINT flags,bool advanced=false){
    auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);
    r.calls++;if(advanced)r.present1Calls++;r.lastFlags=flags;
    if(advanced&&r.present1Calls==1)trace(r,"present1-first",chain);
    if(flags&DXGI_PRESENT_TEST)return;
    if(r.state.stopRequested){stop(r);return;}
    const auto incomingIdentity=ObjectHooks::identityOf(chain);
    const bool sameChain=(chain==r.chain)&&(!incomingIdentity||incomingIdentity==r.chainIdentity);
    if(!sameChain){
        DXGI_SWAP_CHAIN_DESC desc{};
        if(FAILED(chain->GetDesc(&desc))||desc.OutputWindow!=r.window){r.ignored++;if(r.ignored<=4)trace(r,"ignore-window",chain);return;}
    }
    ObjectHooks::activate(chain);
    if(r.initialized&&r.renderThread!=GetCurrentThreadId()){

        r.ui.adoptSerializedThread();r.renderThread=GetCurrentThreadId();r.handoffs++;
        if(r.handoffs<=16)trace(r,"thread-handoff",chain);
    }
    if(!sameChain){
        unavailable(r);
        r.chain=chain;r.chainIdentity=incomingIdentity;r.retryAt=0;r.chains++;if(r.chains<=16)trace(r,"chain-change");
    }
    if(!r.initialized&&GetTickCount64()<r.retryAt)return;

    Frontend::beforeFrame(r.state,r.testing);
    if(r.state.stopRequested){stop(r);return;}
    if(!r.initialized){
        if(!r.ui.initialize(r.window,chain)){unavailable(r);r.initFailures++;if(r.initFailures<=8)trace(r,"init-failed");return;}
        r.initialized=true;r.renderThread=GetCurrentThreadId();
        trace(r,"ui-initialized");
    }
    const bool rendered=r.ui.render(r.state);
    if(!rendered||!r.ui.initialized()){
        if(r.state.stopRequested){stop(r);return;}
        unavailable(r);trace(r,"device-unavailable");return;
    }
    r.frames++;
    if(r.ui.frameWasPredicated())r.predicated++;
    if(r.state.stopRequested)stop(r);
}
bool deviceFailure(HRESULT value){return value==DXGI_ERROR_DEVICE_REMOVED||value==DXGI_ERROR_DEVICE_RESET||value==DXGI_ERROR_DEVICE_HUNG||value==DXGI_ERROR_DRIVER_INTERNAL_ERROR;}
bool matchesActiveChain(const Runtime& r,IDXGISwapChain* chain) noexcept {
    if(!r.chain)return false;
    if(chain==r.chain)return true;
    const auto id=ObjectHooks::identityOf(chain);
    return id&&id==r.chainIdentity;
}
void result(IDXGISwapChain* chain,HRESULT value){
    auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);
    if(value!=r.lastResult){r.lastResult=value;trace(r,"present-result");}
    if(matchesActiveChain(r,chain)&&deviceFailure(value)&&r.initialized)unavailable(r);
}
void frameFailed() noexcept {
    try{auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);r.state.stopRequested=true;stop(r);}
    catch(...){runtime().state.stopRequested=true;}
}
HRESULT STDMETHODCALLTYPE present(IDXGISwapChain* chain,UINT sync,UINT flags){
    PresentationScope scope;
    if(scope.outer)try{frame(chain,flags);}catch(...){frameFailed();OutputDebugStringW(L"MoreCombatInfo: overlay frame failed; system Present still forwarded\n");}
    const auto hr=FORWARD_PRESENT(chain)(chain,sync,flags);if(scope.outer)result(chain,hr);return hr;
}
HRESULT STDMETHODCALLTYPE present1(IDXGISwapChain1* chain,UINT sync,UINT flags,const DXGI_PRESENT_PARAMETERS* parameters){
    PresentationScope scope;
    if(scope.outer)try{frame(chain,flags,true);}catch(...){frameFailed();OutputDebugStringW(L"MoreCombatInfo: overlay frame failed; system Present1 still forwarded\n");}
    const auto hr=FORWARD_PRESENT1(chain)(chain,sync,flags,parameters);if(scope.outer)result(chain,hr);return hr;
}
HRESULT STDMETHODCALLTYPE fullscreen(IDXGISwapChain* chain,BOOL enable,IDXGIOutput* target){
    auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);
    if(matchesActiveChain(r,chain)&&r.initialized)r.ui.releaseRenderTarget();
    const auto hr=FORWARD_FULLSCREEN(chain)(chain,enable,target);r.lastResult=hr;
    if(matchesActiveChain(r,chain)&&deviceFailure(hr))unavailable(r);
    trace(r,"fullscreen",chain);return hr;
}
HRESULT STDMETHODCALLTYPE resize(IDXGISwapChain* chain,UINT count,UINT width,UINT height,DXGI_FORMAT format,UINT flags){
    auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);
    if(matchesActiveChain(r,chain)&&r.initialized)r.ui.releaseRenderTarget();
    const auto hr=FORWARD_RESIZE(chain)(chain,count,width,height,format,flags);r.lastResult=hr;
    if(matchesActiveChain(r,chain)&&deviceFailure(hr))unavailable(r);
    trace(r,"resize",chain);return hr;
}
HRESULT STDMETHODCALLTYPE resize1(IDXGISwapChain3* chain,UINT count,UINT width,UINT height,DXGI_FORMAT format,UINT flags,const UINT* nodeMask,IUnknown* const* presentQueue){
    auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);
    if(matchesActiveChain(r,chain)&&r.initialized)r.ui.releaseRenderTarget();
    const auto hr=FORWARD_RESIZE1(chain)(chain,count,width,height,format,flags,nodeMask,presentQueue);r.lastResult=hr;
    if(matchesActiveChain(r,chain)&&deviceFailure(hr))unavailable(r);
    trace(r,"resize1",chain);return hr;
}
std::wstring queryModulePath(HMODULE mod) {
    for(DWORD cap=MAX_PATH;cap<=32768;cap*=2){
        std::wstring buf(cap,L'\0');
        const DWORD n=GetModuleFileNameW(mod,&buf[0],cap);
        if(!n)return {};
        if(n<cap){buf.resize(n);return buf;}
    }
    return {};
}
void configuration(Runtime& r){
    r.configured=true;
    const auto exePath=queryModulePath(nullptr);
    if(exePath.empty())return;
    const auto exeSlash=exePath.find_last_of(L"\\/");
    const wchar_t* leaf=exeSlash==std::wstring::npos?exePath.c_str():exePath.c_str()+exeSlash+1;
    if(_wcsicmp(leaf,Frontend::executableName())!=0)return;
    HMODULE own=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&observeSwapChain),&own))return;
    auto ini=queryModulePath(own);
    if(ini.empty())return;
    const auto slash=ini.find_last_of(L"\\/");if(slash==std::wstring::npos)return;
    ini.resize(slash+1);ini+=Frontend::settingsFileName();
    r.enabled=Frontend::configure(ini,r.state);
}
}
void observeSwapChain(IDXGISwapChain* chain) noexcept {
    if(!chain)return;
    try{
        auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);if(!r.configured)configuration(r);
        if(!r.enabled||r.state.stopRequested)return;

        DXGI_SWAP_CHAIN_DESC desc{};
        if(FAILED(chain->GetDesc(&desc))||!desc.OutputWindow)return;
        ObjectHooks::connect(chain,reinterpret_cast<void*>(&present),reinterpret_cast<void*>(&present1),
            reinterpret_cast<void*>(&resize),&observeSwapChain,reinterpret_cast<void*>(&resize1),
            reinterpret_cast<void*>(&fullscreen),&onSwapDestroyed);
        if(!r.installed){r.window=desc.OutputWindow;r.chain=chain;r.chainIdentity=ObjectHooks::identityOf(chain);r.installed=true;trace(r,"object-hooks-ready");}
    }catch(...){OutputDebugStringW(L"MoreCombatInfo: prototype unavailable; system D3D11 creation preserved\n");}
}
#ifdef LAB_OVERLAY_TEST
void configureOverlayForTest(){auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);r.configured=true;r.enabled=true;r.testing=true;}
void inspectOverlayForTest(bool& initialized,bool& stopped){auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);initialized=r.initialized;stopped=r.state.stopRequested;}
void stopOverlayForTest(){auto& r=runtime();std::lock_guard<LabSync::Mutex> lock(r.graphics);LabUi::requestStop(r.state);}
#endif
}
