#define NOMINMAX
#include "ui.h"
#include "configuration.h"
#include "read_only_ini.h"
#include "diagnostics/diagnostics.h"
#include "diagnostics/publisher.h"
#include "diagnostics_path.h"
#include "../charge_time/attack_prediction.h"
#include "sampler.h"
#include "../runtime/frontend.h"
#include <Windows.h>
#include <filesystem>
#include <string>

namespace LabRuntime::Frontend {
namespace {
struct Session {
    std::filesystem::path gameDirectory;
    MoreCombatInfo::Configuration::ReadOnlyIni config;
    MoreCombatInfo::Sampler distances;
    bool diagnosticsEnabled=false;
    std::wstring diagnosticsDirectory;
};
Session& session() {
    static auto* value=new Session;
    return *value;
}

void onDiagnosticsDirectoryChanged(const std::wstring& newDirectory) {
    AttackPrediction::configureGuardLog(newDirectory);
}

void applyDiagnostics(LabUi::State& state,bool force) {
    auto& current=session();
    const auto& display=state.readOnly.display;
    const bool enabled=display.enabled&&display.diagnostics;
    if(!force&&enabled==current.diagnosticsEnabled&&
       (!enabled||display.directory==current.diagnosticsDirectory))
        return;
    const auto localAppData=MoreCombatInfo::environmentLocalAppData();
    const auto directory=MoreCombatInfo::configuredDiagnosticsDirectory(display.directory,
        current.gameDirectory,localAppData);
    const auto fallback=MoreCombatInfo::fallbackDiagnosticsDirectory(display.directory,
        current.gameDirectory,localAppData);
    const bool configured=MoreCombatInfo::Diagnostics::configure(directory,enabled,
        64ull*1024*1024,fallback,&onDiagnosticsDirectoryChanged);
    if(enabled&&configured)AttackPrediction::configureGuardLog(directory,fallback);
    else AttackPrediction::configureGuardLog(L"");
    current.diagnosticsEnabled=enabled;
    current.diagnosticsDirectory=display.directory;
    state.diagnosticsEnabled=enabled&&configured;
}
}

const wchar_t* executableName() noexcept { return L"Fallout76.exe"; }
const wchar_t* settingsFileName() noexcept { return L"MoreCombatInfo.ini"; }

bool configure(const std::wstring& ini,LabUi::State& state) {
    auto& current=session();
    const std::filesystem::path iniPath(ini);
    current.gameDirectory=iniPath.parent_path();
    current.config=MoreCombatInfo::Configuration::ReadOnlyIni(ini);
    state.readOnly=current.config.poll(0);
    state.displayMode=MoreCombatInfo::parseDisplayMode(state.readOnly.display.mode);
    state.hudOnlyInVats=state.readOnly.display.onlyInVats;

    const auto languagePath=iniPath.parent_path()/L"lang"/L"en-US.ini";
    state.languageError.clear();
    state.text.load(languagePath.wstring(),state.languageError);

    applyDiagnostics(state,true);
    if(!state.languageError.empty())MoreCombatInfo::Diagnostics::trace(state.languageError.data(),state.languageError.size());
    return state.readOnly.display.enabled;
}

void beforeFrame(LabUi::State& state,bool testing) {
    if(state.stopRequested)return;
    auto& current=session();

    state.readOnly=current.config.poll(GetTickCount64());
    state.displayMode=MoreCombatInfo::parseDisplayMode(state.readOnly.display.mode);
    state.hudOnlyInVats=state.readOnly.display.onlyInVats;
    applyDiagnostics(state,false);

    if(!testing&&state.readOnly.display.enabled){
        current.distances.setTraceUi(state.displayMode==MoreCombatInfo::DisplayMode::Detailed||
                                     state.displayMode==MoreCombatInfo::DisplayMode::Diagnostic);
        Distance::Snapshot published{};
        if(current.distances.poll(GetTickCount64(),published))
            MoreCombatInfo::Diagnostics::publishSnapshot(published,current.distances.stats());
        current.distances.latest(state.distanceSnapshot);

        if(current.distances.unsupported()){
            state.stopRequested=true;
            current.distances.stopAsync();
            return;
        }
    }
}

void stop() noexcept {
    session().distances.stopAsync();
}

void trace(const char* line,std::size_t size) noexcept {
    MoreCombatInfo::Diagnostics::trace(line,size);
}
}
