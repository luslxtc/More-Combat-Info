#define NOMINMAX
#include <Windows.h>
#include "ui.h"
#include "diagnostics/diagnostics.h"
#include "../../libs/imgui/imgui.h"
#include <algorithm>

namespace LabUi {
namespace {
struct FixedLayout {
    std::uint64_t page;
    unsigned position;
    float offsetX;
    float offsetY;
};

void applyTheme(bool dark) {
    if(dark)ImGui::StyleColorsDark();else ImGui::StyleColorsLight();
    auto& style=ImGui::GetStyle();
    style.WindowPadding=ImVec2(14,12);
    style.FramePadding=ImVec2(8,5);
    style.ItemSpacing=ImVec2(8,4);
    style.WindowRounding=8;
    style.FrameRounding=4;
    style.TabRounding=4;
    if(dark){
        style.Colors[ImGuiCol_WindowBg]=ImVec4(0.065f,0.085f,0.11f,0.97f);
        style.Colors[ImGuiCol_TitleBgActive]=ImVec4(0.09f,0.16f,0.20f,1);
        style.Colors[ImGuiCol_Button]=ImVec4(0.13f,0.30f,0.34f,1);
        style.Colors[ImGuiCol_ButtonHovered]=ImVec4(0.17f,0.42f,0.46f,1);
        style.Colors[ImGuiCol_ButtonActive]=ImVec4(0.12f,0.36f,0.40f,1);
        style.Colors[ImGuiCol_FrameBg]=ImVec4(0.12f,0.17f,0.22f,1);
        style.Colors[ImGuiCol_Tab]=ImVec4(0.09f,0.15f,0.19f,1);
        style.Colors[ImGuiCol_TabSelected]=ImVec4(0.13f,0.30f,0.34f,1);
    }
}
std::string shortLabel(const MoreCombatInfo::Group& group,const MoreCombatInfo::Field& field) {

    if(group.id=="RangeRetention"&&field.label.find("Distance")!=std::string::npos)
        return "Distance";
    const std::pair<const char*,const char*> names[]={
        {"RangeRetention","Range retention R"},{"BaseDamage","B"},{"Additive","A"},
        {"Multiplicative","M"},{"BodyPart","W"},{"ArmorRetention","Armor retention"},
        {"IncomingEP36","EP36"},{"PerProjectile","Damage / projectile"},{"PerShot","Damage / shot"},
        {"EP35","EP35"},{"RawBodyPart","W0"},{"ResistanceBefore","Resistance"},
        {"ResistanceAfter","After penetration"},{"EP94","EP94"},{"PreArmor","Pre-armor"},
        {"PostArmor","Post-armor"},{"PreRange","Pre-range"},{"VATSDistance","VATS range"},{"TypeAdditive","q"}};
    for(const auto& item:names)if(group.id==item.first){
        if(group.fields.size()==1)return item.second;
        const auto space=field.label.find_last_of(' ');
        auto type=space==std::string::npos?field.label:field.label.substr(space+1);
        if(type=="00060A81")type="Energy";
        else if(type=="00060A87")type="Physical";
        return std::string(item.second)+" ["+type+"]";
    }
    return field.label;
}
void renderHud(State& state,const std::vector<MoreCombatInfo::Group>& model,const FixedLayout& fixed) {
    const auto* viewport=ImGui::GetMainViewport();
    struct Row {std::string text;float height;bool muted;};
    const auto& style=ImGui::GetStyle();
    float width=std::min(440.0f*ImGui::GetFontSize()/16.0f,std::max(100.0f,viewport->Size.x-36.0f));
    float inner=std::max(20.0f,width-style.WindowPadding.x*2);
    const float maxHeight=std::max(100.0f,viewport->Size.y-90.0f);
    float fixedHeight=style.WindowPadding.y*2+ImGui::GetTextLineHeightWithSpacing()*3+8;
    float available=std::max(ImGui::GetTextLineHeightWithSpacing(),maxHeight-fixedHeight);
    std::vector<Row> rows;
    for(const auto& group:model)for(const auto& field:group.fields){
        auto line=shortLabel(group,field)+": "+field.value;
        if(!field.errorCode.empty())line+=" ["+field.errorCode+"]";
        else if(field.badge=="ESTIMATE")line+=" ~";
        rows.push_back({line,ImGui::CalcTextSize(line.c_str(),nullptr,false,inner).y+style.ItemSpacing.y,
            field.muted||field.value=="--"});
    }
    const auto warning=MoreCombatInfo::Diagnostics::warningText(state.distanceSnapshot.attack);
    float fit=ImGui::CalcTextSize("More Combat Info | Diagnostic").x;
    if(!warning.empty())fit=std::max(fit,ImGui::CalcTextSize(warning.c_str()).x);
    for(const auto& row:rows)fit=std::max(fit,ImGui::CalcTextSize(row.text.c_str()).x);
    width=std::min(width,fit+style.WindowPadding.x*2+8);
    inner=std::max(20.0f,width-style.WindowPadding.x*2);
    if(!warning.empty())fixedHeight+=ImGui::CalcTextSize(warning.c_str(),nullptr,false,inner).y+style.ItemSpacing.y;
    available=std::max(ImGui::GetTextLineHeightWithSpacing(),maxHeight-fixedHeight);
    for(auto& row:rows)row.height=ImGui::CalcTextSize(row.text.c_str(),nullptr,false,inner).y+style.ItemSpacing.y;
    std::vector<std::size_t> pages{0};float height=0;
    for(std::size_t i=0;i<rows.size();++i){
        if(height>0&&height+rows[i].height>available){pages.push_back(i);height=0;}
        height+=rows[i].height;
    }
    const auto requestedPage=std::max<std::uint64_t>(1,fixed.page)-1;
    state.hudPages=pages.size();
    state.hudPage=static_cast<std::size_t>(std::min<std::uint64_t>(requestedPage,pages.size()-1));
    const auto begin=pages[state.hudPage];
    const auto end=state.hudPage+1<pages.size()?pages[state.hudPage+1]:rows.size();
    float bodyHeight=0;for(auto i=begin;i<end;++i)bodyHeight+=rows[i].height;
    const ImVec2 contentSize(width,std::min(maxHeight,fixedHeight+bodyHeight));
    const bool right=fixed.position!=1;
    const bool top=fixed.position==2;
    float px=right?viewport->Pos.x+viewport->Size.x-contentSize.x-18:viewport->Pos.x+18;
    float py=top?viewport->Pos.y+18:viewport->Pos.y+(viewport->Size.y-contentSize.y)*0.5f;

    const float maxX=viewport->Pos.x+std::max(0.0f,viewport->Size.x-contentSize.x);
    const float maxY=viewport->Pos.y+std::max(0.0f,viewport->Size.y-contentSize.y);
    px=std::clamp(px+fixed.offsetX,viewport->Pos.x,maxX);
    py=std::clamp(py+fixed.offsetY,viewport->Pos.y,maxY);
    ImGui::SetNextWindowPos(ImVec2(px,py),ImGuiCond_Always);
    ImGui::SetNextWindowSize(contentSize,ImGuiCond_Always);

    ImGui::SetNextWindowContentSize(ImVec2(inner,contentSize.y-style.WindowPadding.y*2));
    ImGui::SetNextWindowScroll(ImVec2(0,0));
    ImGui::SetNextWindowBgAlpha(0.72f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(0.04f,0.06f,0.08f,1));
    const auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoInputs;
    if(ImGui::Begin("##MoreCombatInfoHUD",nullptr,flags)){
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(0.75f,0.96f,0.88f,1));
        ImGui::Text("%s | %s",state.text.get("Hud.title").c_str(),MoreCombatInfo::displayModeName(state.displayMode));
        ImGui::TextDisabled("%s",state.text.get("Hud.estimate").c_str());
        if(!warning.empty()){
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+inner);
            ImGui::TextColored(ImVec4(1,0.75f,0.3f,1),"%s",warning.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Separator();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+inner);
        for(auto i=begin;i<end;++i){
            if(rows[i].muted)ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextUnformatted(rows[i].text.c_str());
            if(rows[i].muted)ImGui::PopStyleColor();
        }
        ImGui::PopTextWrapPos();
        if(pages.size()>1){
            const auto& label=state.text.get("Hud.page");
            ImGui::TextDisabled("%s %zu / %zu",label.c_str(),state.hudPage+1,pages.size());
        }
        ImGui::PopStyleColor();
#ifdef MORE_COMBAT_INFO_UI_TEST
        const auto pos=ImGui::GetWindowPos(),size=ImGui::GetWindowSize();
        state.lastHudWidth=size.x;state.lastHudHeight=size.y;
        state.lastDiagnosticNotice=!warning.empty();
        state.lastHudFontSize=ImGui::GetFontSize();
        state.lastHudScrollMaxY=ImGui::GetScrollMaxY();
        state.lastHudNoDecoration=(flags&ImGuiWindowFlags_NoDecoration)!=0;
        state.lastHudContentSized=contentSize.x>0.0f&&contentSize.y>0.0f;
        state.lastHudX=pos.x;state.lastHudY=pos.y;
        state.lastHudFits=pos.x>=viewport->Pos.x&&pos.y>=viewport->Pos.y&&
            pos.x+size.x<=viewport->Pos.x+viewport->Size.x&&pos.y+size.y<=viewport->Pos.y+viewport->Size.y;
        state.lastHudLines=end-begin;
#endif
    }
    ImGui::End();
    ImGui::PopStyleColor();
}
void renderFrame(State& state) {
    if(state.stopRequested)return;
    applyTheme(true);
    const float oldScale=ImGui::GetIO().FontGlobalScale;
    const float desiredPixels=std::clamp(ImGui::GetMainViewport()->Size.y*(16.0f/900.0f),16.0f,64.0f);
    const ImFont* activeFont=ImGui::GetFont();
    const float basePixels=(activeFont&&activeFont->FontSize>0.0f)?activeFont->FontSize:16.0f;
    ImGui::GetIO().FontGlobalScale=desiredPixels/basePixels;
    ImGui::PushFont(nullptr);

    const bool hudVisible=state.readOnly.display.enabled&&(!state.hudOnlyInVats||
        state.distanceSnapshot.vats==Distance::Status::Ready||state.distanceSnapshot.locked.identityValid);
#ifdef MORE_COMBAT_INFO_UI_TEST
    state.lastHudVisible=hudVisible;
#endif
    if(hudVisible){
        const auto sampledAt=state.distanceSnapshot.attack.sampledAt;
        const auto now=GetTickCount64();
        const auto ageBucket=sampledAt!=0&&now>=sampledAt?(now-sampledAt)/100:0;
        const bool live=MoreCombatInfo::sampleIsLive(state.distanceSnapshot,now);
        if(!state.modelValid||state.cachedMode!=state.displayMode||state.cachedSampleAt!=sampledAt||
           state.cachedAgeBucket!=ageBucket||state.cachedLive!=live){
            state.modelCache=MoreCombatInfo::buildViewModel(state.distanceSnapshot,state.text,
                state.displayMode,now);
            state.cachedMode=state.displayMode;state.cachedSampleAt=sampledAt;
            state.cachedAgeBucket=ageBucket;state.cachedLive=live;state.modelValid=true;
        }
        const FixedLayout layout{state.readOnly.page,state.readOnly.position,
            state.readOnly.offsetX,state.readOnly.offsetY};
        renderHud(state,state.modelCache,layout);
    }
    ImGui::PopFont();ImGui::GetIO().FontGlobalScale=oldScale;
}
}

void requestStop(State& state) noexcept {
    state.stopRequested=true;
}
void render(State& state) {
    state.displayMode=MoreCombatInfo::parseDisplayMode(state.readOnly.display.mode);
    state.hudOnlyInVats=state.readOnly.display.onlyInVats;
    renderFrame(state);
}
}
