#pragma once
#include "sync.h"
#include <dxgi1_6.h>
#include <map>
#include <memory>
#include <mutex>
#include <vector>
#include <algorithm>
#include <array>
#include <wrl/client.h>
#include <stdexcept>

namespace ObjectHooks {
inline bool readSlot(void* const* address,void*& value) noexcept {
    __try { value=*address; return true; }
    __except((GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||
               GetExceptionCode()==EXCEPTION_IN_PAGE_ERROR)?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH) { value=nullptr; return false; }
}
struct Record {
    void** original=nullptr;

    std::vector<void*> table;
    IUnknown* identity=nullptr;
    bool factory=false;
    bool attached=false;
    std::unique_ptr<Record> retiredNext;
    void** published() noexcept { return table.size()>1?&table[1]:nullptr; }
};
inline auto& retired=*new std::unique_ptr<Record>;
inline IUnknown* activeSwap=nullptr;
#ifdef LAB_OVERLAY_TEST
inline int failPublishAfter=-1;
#endif
inline LabSync::Mutex mutex;
inline auto& records=*new std::map<void*,std::unique_ptr<Record>>;
inline thread_local bool preparing=false;
inline void (*observe)(IDXGISwapChain*)=nullptr;
inline void (*destroyed)(IUnknown*)=nullptr;
inline void* present=nullptr;inline void* present1=nullptr;inline void* resize=nullptr;inline void* resize1=nullptr;inline void* fullscreen=nullptr;
inline void install(IUnknown*,bool);
template<class F> F original(void* object,unsigned slot){std::lock_guard<LabSync::Mutex> lock(mutex);auto it=records.find(object);return reinterpret_cast<F>(it!=records.end()?it->second->original[slot]:(*reinterpret_cast<void***>(object))[slot]);}
inline IUnknown* identityOf(void* object) noexcept {std::lock_guard<LabSync::Mutex> lock(mutex);auto it=records.find(object);return it!=records.end()?it->second->identity:nullptr;}
inline void detachLocked(bool factory,IUnknown* except=nullptr){
    for(auto& item:records){auto& r=*item.second;if(r.factory!=factory||r.identity==except||(!factory&&r.identity==activeSwap)||!r.attached)continue;
        auto* pub=r.published();
        auto* current=InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(item.first),r.original,pub);
        if(current==pub||current==r.original)r.attached=false;
    }
}
inline void detach(bool factory,IUnknown* except=nullptr){
    std::lock_guard<LabSync::Mutex> lock(mutex);
    detachLocked(factory,except);
}
inline void activate(void* object){std::lock_guard<LabSync::Mutex> lock(mutex);auto it=records.find(object);if(it!=records.end()){activeSwap=it->second->identity;detachLocked(false,activeSwap);}}
inline void stopObservation(){std::lock_guard<LabSync::Mutex> lock(mutex);activeSwap=nullptr;detachLocked(false);detachLocked(true);}
inline void retire(std::map<void*,std::unique_ptr<Record>>::iterator it){
    auto record=std::move(it->second);records.erase(it);record->attached=false;record->retiredNext=std::move(retired);retired=std::move(record);
}
inline ULONG STDMETHODCALLTYPE release(IUnknown* self){
    using Fn=ULONG(STDMETHODCALLTYPE*)(IUnknown*);
    Fn orig=nullptr;
    IUnknown* id=nullptr;
    bool isFactory=false;
    {
        std::lock_guard<LabSync::Mutex> lock(mutex);
        auto it=records.find(self);
        if(it!=records.end()){
            orig=reinterpret_cast<Fn>(it->second->original[2]);
            id=it->second->identity;
            isFactory=it->second->factory;
        }else{
            orig=reinterpret_cast<Fn>((*reinterpret_cast<void***>(self))[2]);
        }
    }
    const ULONG remaining=orig(self);
    if(remaining==0&&!preparing&&id){
        {
            std::lock_guard<LabSync::Mutex> lock(mutex);
            if(!isFactory&&activeSwap==id)activeSwap=nullptr;
            for(auto it=records.begin();it!=records.end();){
                if(it->second->identity==id){
                    auto record=std::move(it->second);
                    it=records.erase(it);
                    record->attached=false;
                    record->retiredNext=std::move(retired);
                    retired=std::move(record);
                }else{
                    ++it;
                }
            }
        }
        if(!isFactory&&destroyed)destroyed(id);
    }
    return remaining;
}
inline HRESULT STDMETHODCALLTYPE query(IUnknown* self,REFIID id,void** out){
    const auto hr=original<HRESULT(STDMETHODCALLTYPE*)(IUnknown*,REFIID,void**)>(self,0)(self,id,out);
    if(SUCCEEDED(hr)&&out&&*out&&!preparing)try{
        if(id==__uuidof(IDXGISwapChain)||id==__uuidof(IDXGISwapChain1)||id==__uuidof(IDXGISwapChain2)||id==__uuidof(IDXGISwapChain3)||id==__uuidof(IDXGISwapChain4))install(static_cast<IUnknown*>(*out),false);
        if(id==__uuidof(IDXGIFactory)||id==__uuidof(IDXGIFactory1)||id==__uuidof(IDXGIFactory2)||id==__uuidof(IDXGIFactory3)||id==__uuidof(IDXGIFactory4)||id==__uuidof(IDXGIFactory5)||id==__uuidof(IDXGIFactory6)||id==__uuidof(IDXGIFactory7))install(static_cast<IUnknown*>(*out),true);
    }catch(...){OutputDebugStringW(L"MoreCombatInfo: interface observation failed; QueryInterface forwarded\n");}return hr;
}
inline HRESULT STDMETHODCALLTYPE create(IDXGIFactory* self,IUnknown* device,DXGI_SWAP_CHAIN_DESC* desc,IDXGISwapChain** out){
    const auto hr=original<HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*,IUnknown*,DXGI_SWAP_CHAIN_DESC*,IDXGISwapChain**)>(self,10)(self,device,desc,out);
    if(SUCCEEDED(hr)&&out&&*out&&observe)observe(*out);return hr;
}
inline HRESULT STDMETHODCALLTYPE hwnd(IDXGIFactory2* self,IUnknown* device,HWND window,const DXGI_SWAP_CHAIN_DESC1* desc,const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* full,IDXGIOutput* restrictOutput,IDXGISwapChain1** out){
    const auto hr=original<decltype(&hwnd)>(self,15)(self,device,window,desc,full,restrictOutput,out);if(SUCCEEDED(hr)&&out&&*out&&observe)observe(*out);return hr;
}
inline HRESULT STDMETHODCALLTYPE core(IDXGIFactory2* self,IUnknown* device,IUnknown* window,const DXGI_SWAP_CHAIN_DESC1* desc,IDXGIOutput* restrictOutput,IDXGISwapChain1** out){
    const auto hr=original<decltype(&core)>(self,16)(self,device,window,desc,restrictOutput,out);if(SUCCEEDED(hr)&&out&&*out&&observe)observe(*out);return hr;
}
inline HRESULT STDMETHODCALLTYPE composition(IDXGIFactory2* self,IUnknown* device,const DXGI_SWAP_CHAIN_DESC1* desc,IDXGIOutput* restrictOutput,IDXGISwapChain1** out){
    const auto hr=original<decltype(&composition)>(self,24)(self,device,desc,restrictOutput,out);if(SUCCEEDED(hr)&&out&&*out&&observe)observe(*out);return hr;
}
inline void install(IUnknown* object,bool factory){
    if(preparing)return;
    struct Scope {Scope(){preparing=true;}~Scope(){preparing=false;}} scope;
    const IID swapIds[]={__uuidof(IDXGISwapChain),__uuidof(IDXGISwapChain1),__uuidof(IDXGISwapChain2),__uuidof(IDXGISwapChain3),__uuidof(IDXGISwapChain4)};
    const IID factoryIds[]={__uuidof(IDXGIFactory),__uuidof(IDXGIFactory1),__uuidof(IDXGIFactory2),__uuidof(IDXGIFactory3),__uuidof(IDXGIFactory4),__uuidof(IDXGIFactory5),__uuidof(IDXGIFactory6),__uuidof(IDXGIFactory7)};
    const unsigned swapSizes[]={18,29,36,40,41},factorySizes[]={12,14,25,26,28,29,30,32};
    std::array<Microsoft::WRL::ComPtr<IUnknown>,9> acquired;
    object->QueryInterface(__uuidof(IUnknown),reinterpret_cast<void**>(acquired[8].GetAddressOf()));
    if(!acquired[8])throw std::runtime_error("COM identity unavailable");
    std::map<IUnknown*,unsigned> aliases;
    for(unsigned i=0;i<(factory?8u:5u);++i){
        if(SUCCEEDED(object->QueryInterface(factory?factoryIds[i]:swapIds[i],reinterpret_cast<void**>(acquired[i].GetAddressOf()))))
            aliases[acquired[i].Get()]=std::max(aliases[acquired[i].Get()],factory?factorySizes[i]:swapSizes[i]);
    }
    struct Pending {IUnknown* object;Record* record;std::unique_ptr<Record> owner;};
    std::vector<Pending> pending;
    std::lock_guard<LabSync::Mutex> lock(mutex);

    constexpr unsigned extendedSlots=128;
    for(const auto& alias:aliases){auto existing=records.find(alias.first);if(existing!=records.end()){auto* current=*reinterpret_cast<void***>(alias.first);if(current==existing->second->published()){existing->second->attached=true;continue;}if(current!=existing->second->original)throw std::runtime_error("COM table owned by another component");retire(existing);}
        auto record=std::make_unique<Record>();record->identity=acquired[8].Get();record->factory=factory;record->attached=true;record->original=*reinterpret_cast<void***>(alias.first);
        void* rtti=nullptr;readSlot(record->original-1,rtti);
        const unsigned targetSlots=std::max(alias.second,extendedSlots);
        record->table.reserve(1+targetSlots);
        record->table.push_back(rtti);
        for(unsigned s=0;s<targetSlots;++s){
            void* entry=nullptr;
            if(!readSlot(record->original+s,entry)){
                if(s<alias.second)throw std::runtime_error("COM table unreadable");
                break;
            }
            record->table.push_back(entry);
        }
        auto* pub=record->published();
        pub[0]=reinterpret_cast<void*>(&query);pub[2]=reinterpret_cast<void*>(&release);
        if(alias.second>3){
            if(factory){pub[10]=reinterpret_cast<void*>(&create);if(alias.second>=25){pub[15]=reinterpret_cast<void*>(&hwnd);pub[16]=reinterpret_cast<void*>(&core);pub[24]=reinterpret_cast<void*>(&composition);}}
            else{
                pub[8]=present;
                if(fullscreen)pub[10]=fullscreen;
                pub[13]=resize;
                if(alias.second>=29&&present1)pub[22]=present1;
                if(alias.second>=40&&resize1)pub[39]=resize1;
            }
        }
        auto* raw=record.get();pending.push_back({alias.first,raw,std::move(record)});
    }
    try{
        for(auto& item:pending)records.emplace(item.object,std::move(item.owner));
        for(auto& item:pending){
#ifdef LAB_OVERLAY_TEST
            if(failPublishAfter==0){failPublishAfter=-1;throw std::runtime_error("injected table publication failure");}
            if(failPublishAfter>0)--failPublishAfter;
#endif
            if(InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(item.object),item.record->published(),item.record->original)!=item.record->original)
                throw std::runtime_error("COM table changed during installation");
#ifdef LAB_OVERLAY_TEST
            if(failPublishAfter==0){failPublishAfter=-1;throw std::runtime_error("injected post-publication failure");}
#endif
        }
        detachLocked(factory,acquired[8].Get());
    }catch(...){
        for(auto& item:pending){auto it=records.find(item.object);if(it==records.end()||it->second.get()!=item.record)continue;
            auto* pub=item.record->published();
            auto* current=InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(item.object),item.record->original,pub);
            if(current==pub||current==item.record->original){
                auto record=std::move(it->second);records.erase(it);record->attached=false;record->retiredNext=std::move(retired);retired=std::move(record);
            }
        }throw;
    }
}
inline void connect(IDXGISwapChain* chain,void* p,void* p1,void* r,void(*callback)(IDXGISwapChain*),
                    void* r1=nullptr,void* fs=nullptr,void(*onDestroyed)(IUnknown*)=nullptr){
    present=p;present1=p1;resize=r;resize1=r1;fullscreen=fs;observe=callback;destroyed=onDestroyed;install(chain,false);
    Microsoft::WRL::ComPtr<IDXGIDevice> device;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory> factory;
    if(SUCCEEDED(chain->GetDevice(IID_PPV_ARGS(&device)))&&SUCCEEDED(device->GetAdapter(&adapter))&&SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory)))){try{install(factory.Get(),true);}catch(...){OutputDebugStringW(L"MoreCombatInfo: factory observation failed; existing swap-chain forwarding retained\n");}}
}
}
