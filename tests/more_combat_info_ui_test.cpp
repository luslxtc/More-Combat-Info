#define NOMINMAX
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include "../src/more_combat_info/ui.h"
#include "../src/more_combat_info/diagnostics/diagnostics.h"
#include "../src/more_combat_info/read_only_ini.h"
#include "../src/runtime/d3d11_ui.h"
#include "../libs/imgui/imgui.h"
#include "../libs/imgui/imgui_internal.h"
#include "../libs/imgui/backends/imgui_impl_dx11.h"
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>

namespace {
int checks=0,failures=0;
void check(bool value,const char* message) {
    ++checks;
    if(!value){++failures;std::printf("FAIL: %s\n",message);}
}
LRESULT CALLBACK window(HWND hwnd,UINT message,WPARAM key,LPARAM data) {
    return DefWindowProcW(hwnd,message,key,data);
}
bool saveFrame(IDXGISwapChain* swap,ID3D11Device* device,ID3D11DeviceContext* context,
               const std::wstring& path) {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> source,copy;
    if(FAILED(swap->GetBuffer(0,IID_PPV_ARGS(&source))))return false;
    D3D11_TEXTURE2D_DESC desc{};source->GetDesc(&desc);
    desc.BindFlags=0;desc.MiscFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    if(FAILED(device->CreateTexture2D(&desc,nullptr,&copy)))return false;
    context->CopyResource(copy.Get(),source.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(context->Map(copy.Get(),0,D3D11_MAP_READ,0,&mapped)))return false;
    BITMAPFILEHEADER header{};BITMAPINFOHEADER info{};
    info.biSize=sizeof(info);info.biWidth=static_cast<LONG>(desc.Width);
    info.biHeight=-static_cast<LONG>(desc.Height);info.biPlanes=1;info.biBitCount=32;
    info.biCompression=BI_RGB;info.biSizeImage=desc.Width*desc.Height*4;
    header.bfType=0x4D42;header.bfOffBits=sizeof(header)+sizeof(info);
    header.bfSize=header.bfOffBits+info.biSizeImage;
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(&header),sizeof(header));
    out.write(reinterpret_cast<const char*>(&info),sizeof(info));
    for(UINT row=0;row<desc.Height;++row)
        out.write(static_cast<const char*>(mapped.pData)+row*mapped.RowPitch,desc.Width*4);
    context->Unmap(copy.Get(),0);
    return static_cast<bool>(out);
}
void clearFrame(IDXGISwapChain* swap,ID3D11Device* device,ID3D11DeviceContext* context) {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> back;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
    if(SUCCEEDED(swap->GetBuffer(0,IID_PPV_ARGS(&back)))&&
       SUCCEEDED(device->CreateRenderTargetView(back.Get(),nullptr,&target))){
        const float background[4]={0.055f,0.065f,0.075f,1.0f};
        context->ClearRenderTargetView(target.Get(),background);
    }
}
std::uint64_t vertices(ID3D11Device* device,ID3D11DeviceContext* context,
                       const std::function<void()>& draw) {
    D3D11_QUERY_DESC desc{D3D11_QUERY_PIPELINE_STATISTICS,0};
    Microsoft::WRL::ComPtr<ID3D11Query> query;
    if(FAILED(device->CreateQuery(&desc,&query)))return 0;
    context->Begin(query.Get());draw();context->End(query.Get());
    D3D11_QUERY_DATA_PIPELINE_STATISTICS data{};
    const auto start=GetTickCount64();
    while(GetTickCount64()-start<5000){
        const auto result=context->GetData(query.Get(),&data,sizeof(data),0);
        if(result==S_OK)return data.VSInvocations;
        if(FAILED(result))break;
        Sleep(1);
    }
    return 0;
}
void populate(LabUi::State& state) {
    auto& attack=state.distanceSnapshot.attack;
    state.distanceSnapshot.vats=Distance::Status::Ready;
    state.distanceSnapshot.retention.status=DamageRetention::Status::Ready;
    state.distanceSnapshot.retention.value=0.8f;
    state.distanceSnapshot.locked.formId=0x00000002;
    state.distanceSnapshot.locked.effectiveDistance=250.0f;
    state.distanceSnapshot.locked.selectionIndex=2;
    state.distanceSnapshot.locked.selectionSlot=7;
    attack.playerId=0x00000001;
    attack.targetId=0x00000002;
    attack.weaponId=0x00186171;
    attack.sampledAt=GetTickCount64();
    attack.sampleStartedAt=attack.sampledAt-25;
    attack.sampleDurationMs=25;
    attack.additive={1.5f,AttackPrediction::Code::Ready};
    attack.multiplicative={1.25f,AttackPrediction::Code::Ready};
    attack.estimate.additive={1.5f,AttackPrediction::Code::Ready};
    attack.estimate.multiplicative={1.25f,AttackPrediction::Code::Ready};
    attack.estimate.mSeed={1.0f,AttackPrediction::Code::Ready};
    attack.estimate.sourceScale={1.0f,AttackPrediction::Code::Ready};
    attack.estimate.assumptions=AttackPrediction::H01|AttackPrediction::H05;
    attack.breakdown.weaponDiscriminator=9;
    attack.breakdown.additiveSeed=1.0f;
    attack.breakdown.multiplicativeSeed=1.0f;
    attack.breakdown.ep35=1.1f;
    attack.breakdown.sourceScale=1.0f;
    attack.breakdown.weaponIndexFactor=1.0f;
    attack.breakdown.weaponEffectFactor=1.0f;
    attack.breakdown.attackDamageMult=1.0f;
    attack.breakdown.pvpFactor=1.0f;
    attack.breakdown.shotCountFactor=1.0f;
    attack.breakdown.fsourceFactor=1.0f;
    attack.breakdown.targetFactor=1.0f;
    attack.breakdown.contextFactor=1.0f;
    attack.breakdown.sneakFactor=1.0f;
    attack.breakdown.criticalFactor=1.0f;
    attack.weakpoint={ {1.25f,AttackPrediction::Code::Ready},2.0f,2.4f,1.25f,
        0,0,attack.weaponId,attack.targetId,0,0,"fixture" };
    attack.incoming.count=2;
    attack.incoming.typesCode=AttackPrediction::Code::Ready;
    attack.incoming.resistanceCode=AttackPrediction::Code::Ready;
    attack.incoming.multiplier={1.4f,AttackPrediction::Code::Ready};
    for(unsigned i=0;i<2;++i){
        auto& type=attack.incoming.types[i];
        type.id=i?0x00060A81:0x00060A87;
        type.code=AttackPrediction::Code::Ready;
        type.resistance.applicable=true;
        type.resistance.code=AttackPrediction::Code::Ready;
        type.resistance.beforeEp37=40.0f+static_cast<float>(i);
        type.resistance.afterEp37=30.0f+static_cast<float>(i);
        type.channel.typeMultiplier=0.9f;
    }
    attack.incoming.damage.count=2;
    attack.incoming.damage.defaultTypeId=0x00060A87;
    attack.incoming.damage.gateCode=AttackPrediction::Code::Ready;
    attack.incoming.damage.defaultBase={10.0f,AttackPrediction::DamageInputState::Ready,
        AttackPrediction::Code::Ready,AttackPrediction::ActorValueInputState::ReadNonzero,false,false};
    attack.incoming.damage.defaultQ={0.5f,AttackPrediction::DamageInputState::Ready,
        AttackPrediction::Code::Ready,AttackPrediction::ActorValueInputState::ReadNonzero,false,false};
    for(unsigned i=0;i<2;++i){
        auto& type=attack.incoming.damage.types[i];
        type.id=i?0x00060A81:0x00060A87;
        type.base=20.0f+static_cast<float>(i);
        type.baseCode=AttackPrediction::Code::Ready;
        type.state=AttackPrediction::DamageInputState::Ready;
        type.q={0.25f,AttackPrediction::DamageInputState::Ready,AttackPrediction::Code::Ready,
            AttackPrediction::ActorValueInputState::ReadNonzero,false,false};
    }
    attack.fullDamage.status=CombatMath::PredictionStatus::Estimate;
    attack.fullDamage.blocker=AttackPrediction::Code::Ready;
    attack.fullDamage.projectiles=5;
    attack.fullDamage.rangeRetention=0.8f;
    attack.fullDamage.beforeArmor=200.0f;
    attack.fullDamage.afterArmor=140.0f;
    attack.fullDamage.postIncoming=112.0f;
    attack.fullDamage.perProjectile=22.4f;
    attack.fullDamage.allProjectiles=112.0f;
    attack.fullDamage.count=2;
    attack.fullDamage.beforeArmorReady=attack.fullDamage.afterArmorReady=
        attack.fullDamage.postIncomingReady=attack.fullDamage.projectileReady=true;
    attack.fullDamage.estimated=attack.fullDamage.estimatedCurrentEquipped=
        attack.fullDamage.estimatedSelectedPart=attack.fullDamage.estimatedImmunity=true;
    for(unsigned i=0;i<2;++i){
        attack.fullDamage.buckets[i].typeId=attack.incoming.types[i].id;
        attack.fullDamage.buckets[i].code=AttackPrediction::Code::Ready;
        attack.fullDamage.buckets[i].damage=i?15.0f:30.0f;
        attack.fullDamage.buckets[i].armorRetention=0.7f;
        attack.fullDamage.buckets[i].afterArmor=i?10.5f:21.0f;
        attack.fullDamage.buckets[i].postIncoming=i?9.0f:18.0f;
    }
    attack.image.verified=true;
    attack.image.module=0x140000000ull;
    attack.image.imageSize=0x0756C000;
}

void runReadOnlyHud(const std::filesystem::path& output,IDXGISwapChain* swap,
                    ID3D11Device* device,ID3D11DeviceContext* context) {
    const auto ini=output/L"read-only-hud.ini";
    const auto replacement=output/L"read-only-hud-replacement.ini";
    std::filesystem::remove(ini);
    MoreCombatInfo::Configuration::ReadOnlyIni config(ini.wstring());
    const auto& defaults=config.poll(0);
    check(defaults.display.mode=="Simple"&&defaults.display.enabled&&defaults.display.onlyInVats&&
        !defaults.display.diagnostics&&defaults.display.directory==L"diagnostics"&&
        defaults.position==0&&defaults.page==1&&defaults.offsetX==0&&defaults.offsetY==0,
        "missing INI uses read-only defaults");

    const auto writeIni=[&](const char* contents) {
        std::ofstream file(replacement,std::ios::binary|std::ios::trunc);
        file<<contents;
        file.close();
        check(file.good()&&MoveFileExW(replacement.c_str(),ini.c_str(),MOVEFILE_REPLACE_EXISTING),
            "offline INI fixture replaced");
    };
    writeIni("[Display]\r\nMode=Diagnostic\r\nOnlyInVats=0\r\n[HUD]\r\nPosition=1\r\nPage=1\r\n"
             "[Diagnostics]\r\nEnabled=1\r\nDirectory=fixture-logs\r\n");
    check(config.poll(999).display.mode=="Simple","INI is not inspected more than once per second");
    const auto& initial=config.poll(1000);
    check(initial.display.mode=="Diagnostic"&&!initial.display.onlyInVats&&initial.display.diagnostics&&
        initial.display.directory==L"fixture-logs"&&initial.position==1,
        "INI changes load on the next poll");

    Microsoft::WRL::ComPtr<ID3D11Texture2D> buffer;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
    const bool ready=SUCCEEDED(swap->GetBuffer(0,IID_PPV_ARGS(&buffer)))&&
        SUCCEEDED(device->CreateRenderTargetView(buffer.Get(),nullptr,&target));
    check(ready,"offscreen WARP render target for read-only HUD");
    if(!ready)return;
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;
    io.DisplaySize=ImVec2(800,370);
    io.DeltaTime=1.0f/60.0f;
    if(!ImGui_ImplDX11_Init(device,context)){
        check(false,"read-only HUD DX11 renderer initializes");
        ImGui::DestroyContext();
        return;
    }
    check(io.BackendPlatformUserData==nullptr,"read-only HUD has no ImGui platform backend");

    LabUi::State state;
    populate(state);
    state.distanceSnapshot.vats=Distance::Status::NoTarget;
    const auto draw=[&](std::uint64_t now) {
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        state.readOnly=config.poll(now);
        LabUi::render(state);
        ImGui::Render();
        auto* renderTarget=target.Get();
        context->OMSetRenderTargets(1,&renderTarget,nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    };
    check(vertices(device,context,[&]{draw(1000);})>0&&state.lastHudVisible&&state.hudPages>1&&
        state.hudPage==0&&state.lastHudFits&&state.displayMode==MoreCombatInfo::DisplayMode::Diagnostic,
        "fixture draws the first diagnostic page through the DX11-only renderer");
    const auto* window=ImGui::FindWindowByName("##MoreCombatInfoHUD");
    check(window&&(window->Flags&ImGuiWindowFlags_NoInputs)==ImGuiWindowFlags_NoInputs&&
        ImGui::FindWindowByName(state.text.get("Hud.title").c_str())==nullptr,
        "read-only HUD accepts no input and never creates the settings window");
    const float x=state.lastHudX;
    const float y=state.lastHudY;

    writeIni("[Display]\r\nMode=Diagnostic\r\nOnlyInVats=0\r\n[HUD]\r\nPosition=1\r\nPage=1\r\n"
             "OffsetX=32\r\nOffsetY=-24\r\n");
    draw(2000);
    check(state.lastHudX==x+32&&state.lastHudY==y-24&&state.lastHudFits,
        "signed pixel offsets apply after the position preset");

    writeIni("[Display]\r\nMode=Diagnostic\r\nOnlyInVats=0\r\n[HUD]\r\nPosition=1\r\nPage=9999999999999999999999\r\n"
             "OffsetX=-1000000\r\nOffsetY=1000000\r\n");
    draw(3000);
    check(state.hudPages>1&&state.hudPage==state.hudPages-1&&state.lastHudFits,
        "huge page selects the last page and offsets stay inside the viewport");
    io.AddMousePosEvent(state.lastHudX+10,state.lastHudY+10);
    io.AddMouseWheelEvent(0,1);
    draw(3100);
    check(state.hudPage==state.hudPages-1,
        "wheel event does not alter read-only HUD state");
    io.DisplaySize=ImVec2(1024,768);
    draw(3200);
    check(state.hudPage==state.hudPages-1&&state.lastHudFits,"page and offsets clamp again after resize");

    writeIni("[Display]\r\nMode=Diagnostic\r\nOnlyInVats=0\r\n[HUD]\r\nPosition=2\r\nPage=1\r\n");
    draw(4300);
    const float viewportWidth=io.DisplaySize.x;
    check(std::fabs(state.lastHudX+state.lastHudWidth+18-viewportWidth)<=1.5f&&
        std::fabs(state.lastHudY-18)<1.5f,"top-right preset keeps Position=2 instead of downgrading");

    std::filesystem::remove(ini);
    draw(5000);
    check(state.displayMode==MoreCombatInfo::DisplayMode::Diagnostic&&state.lastHudVisible,
        "temporary loss of the INI keeps the last readable settings");
    writeIni("[Display]\r\nMode=Detailed\r\n[HUD]\r\nPosition=9\r\nPage=-1\r\nOffsetX=nan\r\nOffsetY=123px\r\n");
    draw(6200);
    const auto& recovered=config.poll(6200);
    check(!state.lastHudVisible&&state.displayMode==MoreCombatInfo::DisplayMode::Detailed&&
        recovered.position==0&&recovered.page==1&&recovered.offsetX==0&&recovered.offsetY==0,
        "valid config recovers after replacement and invalid HUD fields use defaults");
    state.distanceSnapshot.locked.identityValid=true;
    draw(6300);
    check(state.lastHudVisible,"a VATS lock shows the read-only HUD");
    writeIni("[Product]\r\nEnabled=0\r\n[Display]\r\nOnlyInVats=0\r\n");
    check(vertices(device,context,[&]{draw(7400);})==0&&!state.lastHudVisible,
        "Product Enabled disables the read-only HUD even with a VATS lock");
    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    context->OMSetRenderTargets(0,nullptr,nullptr);
}
}

int wmain(int argc,wchar_t** argv) {
    std::setvbuf(stdout,nullptr,_IONBF,0);
    const std::filesystem::path root=argc>1?argv[1]:L".";
    LabUi::State state;
    std::string textError;
    check(state.text.load((root/L"lang"/L"en-US.ini").wstring(),textError),
        "English text resource load");
    populate(state);

    WNDCLASSW wc{};wc.lpfnWndProc=window;wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"MoreCombatInfoOfflineHost";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    check(RegisterClassW(&wc)!=0,"offline window class");
    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,L"More Combat Info offline UI",
        WS_OVERLAPPEDWINDOW,0,0,1000,800,nullptr,nullptr,wc.hInstance,nullptr);
    check(hwnd!=nullptr,"hidden WARP window");
    if(!hwnd)return 1;

    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount=2;desc.BufferDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BufferDesc.Width=1400;desc.BufferDesc.Height=700;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.OutputWindow=hwnd;
    desc.SampleDesc.Count=1;desc.Windowed=TRUE;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swap;
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    check(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,
        nullptr,0,D3D11_SDK_VERSION,&desc,&swap,&device,nullptr,&context)),"WARP graphics");
    if(!swap)return 1;

    LabRuntime::D3D11Ui ui;
    check(ui.initialize(hwnd,swap.Get()),"More Combat Info D3D11 UI session");
    wchar_t own[32768]{};GetModuleFileNameW(nullptr,own,32768);
    std::filesystem::path output(own);output=output.parent_path();
    const std::array<const char*,3> modes{{"Simple","Detailed","Diagnostic"}};
    const std::array<const wchar_t*,3> names{{L"simple.bmp",L"detailed.bmp",L"diagnostic.bmp"}};
    std::array<std::uint64_t,3> hashes{};
    std::array<float,3> heights{};
    for(std::size_t i=0;i<modes.size();++i){
        state.readOnly.display.mode=modes[i];
        state.readOnly.display.onlyInVats=false;
        clearFrame(swap.Get(),device.Get(),context.Get());
        check(vertices(device.Get(),context.Get(),[&]{ui.render(state);})>0,
            "mode renders through the read-only options");
        heights[i]=state.lastHudHeight;
        std::printf("HUD mode %zu: %.1f x %.1f, scroll max %.1f\n",i,
            state.lastHudWidth,state.lastHudHeight,state.lastHudScrollMaxY);
        check(state.lastHudNoDecoration,"main HUD requested a decorated window");
        check(state.lastHudContentSized,"main HUD did not calculate its size from content");
        check(state.lastHudScrollMaxY<=0.0f,"main HUD content became scrollable");
        check(state.lastHudFits,"HUD extends outside the client viewport");
        std::size_t expectedRows=0,totalRows=0;
        for(const auto& item:state.modelCache)expectedRows+=item.fields.size();
        const auto pages=state.hudPages;
        for(std::size_t page=0;page<pages;++page){
            state.readOnly.page=page+1;
            check(ui.render(state),"HUD page render failed");
            check(state.lastHudFits&&state.lastHudScrollMaxY<=0,"HUD page is clipped or scrolls invisibly");
            totalRows+=state.lastHudLines;
        }
        check(totalRows==expectedRows,"some mode fields are unreachable through HUD pages");
        state.readOnly.page=1;check(ui.render(state),"first HUD page restore failed");
        const auto path=(output/names[i]).wstring();
        check(saveFrame(swap.Get(),device.Get(),context.Get(),path),"mode frame capture");
        const auto bytes=std::filesystem::file_size(path);
        std::ifstream input(path,std::ios::binary);
        std::string content(std::istreambuf_iterator<char>(input),{});
        hashes[i]=std::hash<std::string>{}(content);
        check(bytes>1024,"captured mode frame is nonempty");
    }
    check(hashes[0]!=hashes[1]&&hashes[1]!=hashes[2]&&hashes[0]!=hashes[2],
        "three display modes produce distinct rendered frames");
    check(heights[0]>0&&heights[1]>0&&heights[2]>0,
        "HUD has no visible content");

    state.readOnly.display.onlyInVats=true;
    state.distanceSnapshot.vats=Distance::Status::NoTarget;
    state.distanceSnapshot.locked.identityValid=false;
    clearFrame(swap.Get(),device.Get(),context.Get());
    {

        D3D11_TEXTURE2D_DESC sentinelDesc{};
        sentinelDesc.Width=16;sentinelDesc.Height=16;sentinelDesc.MipLevels=1;sentinelDesc.ArraySize=1;
        sentinelDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;sentinelDesc.SampleDesc.Count=1;
        sentinelDesc.Usage=D3D11_USAGE_DEFAULT;sentinelDesc.BindFlags=D3D11_BIND_RENDER_TARGET;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> sentinelTex;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> sentinelRtv;
        if(SUCCEEDED(device->CreateTexture2D(&sentinelDesc,nullptr,&sentinelTex))&&
           SUCCEEDED(device->CreateRenderTargetView(sentinelTex.Get(),nullptr,&sentinelRtv))){
            auto* rawSentinel=sentinelRtv.Get();
            context->OMSetRenderTargets(1,&rawSentinel,nullptr);
            check(vertices(device.Get(),context.Get(),[&]{ui.render(state);})==0,
                "HUD is still drawn without a VATS target");
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> afterRtv;
            context->OMGetRenderTargets(1,&afterRtv,nullptr);
            check(afterRtv.Get()==sentinelRtv.Get(),"empty HUD frame preserved bound OM render target");
            context->OMSetRenderTargets(0,nullptr,nullptr);
        }
    }
    check(!state.lastHudVisible,"OnlyInVats did not hide the HUD");
    const bool hiddenRendered=ui.render(state);
    check(hiddenRendered&&!state.lastHudVisible,
        "read-only HUD does not draw while the VATS gate is closed");
    state.distanceSnapshot.locked.identityValid=true;
    state.distanceSnapshot.vats=Distance::Status::ScaleUnavailable;
    check(vertices(device.Get(),context.Get(),[&]{ui.render(state);})>0&&state.lastHudVisible,
        "a verified VATS target was hidden by an unavailable distance scale");
    state.distanceSnapshot.vats=Distance::Status::Ready;
    check(ui.render(state)&&state.lastHudVisible,"HUD did not stay visible for a VATS lock");
    state.readOnly.display.onlyInVats=false;
    state.distanceSnapshot.vats=Distance::Status::NoTarget;
    state.distanceSnapshot.locked.identityValid=false;
    check(vertices(device.Get(),context.Get(),[&]{ui.render(state);})>0&&state.lastHudVisible,
        "OnlyInVats=0 did not restore the always-on HUD");
    state.distanceSnapshot.vats=Distance::Status::Ready;
    state.readOnly.display.onlyInVats=true;
    ui.render(state);
    state.distanceSnapshot.attack.sampledAt=GetTickCount64();
    clearFrame(swap.Get(),device.Get(),context.Get());
    check(ui.render(state),"fresh sample refresh failed");
    state.readOnly.display.mode="Simple";ui.render(state);
    const auto normalLines=state.lastHudLines;
    namespace D=MoreCombatInfo::Diagnostics;
    D::configure(L"",true);
    check(ui.render(state)&&state.lastDiagnosticNotice&&state.lastHudLines==normalLines,"diagnostics directory failure HUD notice missing");
    D::configure((output/L"diagnostics-ui").wstring(),true);
    check(ui.render(state)&&!state.lastDiagnosticNotice&&state.lastHudLines==normalLines,"diagnostics HUD notice does not clear after recovery");
    D::configure(L"",false);
    check(state.cachedLive,"fresh UI sample was not marked live");
    state.distanceSnapshot.attack.sampledAt=GetTickCount64()-MoreCombatInfo::liveSampleAgeLimitMs-1;
    clearFrame(swap.Get(),device.Get(),context.Get());
    check(ui.render(state),"stale sample render failed");
    check(!state.cachedLive,"UI model cache did not invalidate an expired sample");
    state.readOnly.display.mode="Diagnostic";
    state.readOnly.display.onlyInVats=false;
    clearFrame(swap.Get(),device.Get(),context.Get());
    check(ui.render(state),"diagnostic mode renders through the read-only options");
    const auto viewportWidth=static_cast<float>(ui.displayWidth());
    const auto viewportHeight=static_cast<float>(ui.displayHeight());
    for(int preset=0;preset<3;++preset){
        state.readOnly.position=static_cast<unsigned>(preset);
        state.readOnly.offsetX=0;state.readOnly.offsetY=0;
        ui.render(state);ui.render(state);
        check(state.lastHudFits,"preset HUD fits viewport");
        check(std::fabs(state.lastHudY-(preset==2?18.0f:(viewportHeight-state.lastHudHeight)*0.5f))<1,"preset vertical alignment");
        check(std::fabs(state.lastHudX-(preset==1?18.0f:viewportWidth-state.lastHudWidth-18))<1,"preset horizontal alignment");
    }
    state.readOnly.position=0;
    state.readOnly.offsetX=-24;state.readOnly.offsetY=31;
    ui.render(state);ui.render(state);
    check(std::fabs(state.lastHudX-(viewportWidth-state.lastHudWidth-18-24))<1.5f&&
        std::fabs(state.lastHudY-((viewportHeight-state.lastHudHeight)*0.5f+31))<1.5f,
        "signed INI offsets apply after the preset");
    state.readOnly.offsetX=0;state.readOnly.offsetY=0;
    for(unsigned phase=0;phase<2;++phase){
        if(phase){
            check(ui.beforeResize(),"release debug back buffer before Resize");
            context->OMSetRenderTargets(0,nullptr,nullptr);
            check(SUCCEEDED(swap->ResizeBuffers(0,1700,1100,DXGI_FORMAT_UNKNOWN,0))&&ui.afterResize(),
                "debug UI recovers after nonuniform Resize");
        }

        check(ui.render(state)&&ui.displayWidth()==(phase?1700u:1400u)&&ui.displayHeight()==(phase?1100u:700u),
            "display size follows the nonuniform swap chain");
        clearFrame(swap.Get(),device.Get(),context.Get());
        check(ui.render(state),"debug UI renders into the resized framebuffer");
    }
    SetWindowPos(hwnd,nullptr,0,0,720,560,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    check(ui.render(state)&&state.lastHudFits,"HUD stays inside the swap-chain viewport after a window change");
    for(const auto dimensions:std::array<std::pair<int,int>,5>{{{1280,720},{1920,1080},{2560,1440},{3440,1440},{3840,2160}}}){
        check(ui.beforeResize(),"release back buffer before resolution matrix resize");
        context->OMSetRenderTargets(0,nullptr,nullptr);
        check(SUCCEEDED(swap->ResizeBuffers(0,static_cast<UINT>(dimensions.first),
            static_cast<UINT>(dimensions.second),DXGI_FORMAT_UNKNOWN,0))&&ui.afterResize(),
            "swap-chain ResizeBuffers across 720p..4K/21:9");
        for(const auto mode:modes){
            state.readOnly.display.mode=mode;
            check(ui.render(state)&&ui.render(state)&&state.lastHudFits&&state.lastHudLines>0&&
                  state.lastHudScrollMaxY<=0.0f,
                "adaptive HUD does not fit viewport and mode");
        }
        if(dimensions.second==2160){
            check(state.lastHudFontSize>30.0f,
                "4K 2160p font scaling breaks through the legacy 25.6px ceiling");
        }
    }
    check(ui.shutdown(),"read-only UI shutdown");
    runReadOnlyHud(output,swap.Get(),device.Get(),context.Get());
    DestroyWindow(hwnd);UnregisterClassW(wc.lpszClassName,wc.hInstance);
    std::printf("More Combat Info UI: %d checks, %d failures; WARP only; no game process\n",checks,failures);
    return failures?1:0;
}
