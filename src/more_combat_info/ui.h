#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "strings.h"
#include "ui_model.h"
#include "read_only_ini.h"
#include "../distance/distance.h"
#include <string>

namespace LabUi {
struct State {
    bool stopRequested=false;
    bool diagnosticsEnabled=false;

    bool hudOnlyInVats=true;
    std::size_t hudPage=0,hudPages=1;
    MoreCombatInfo::DisplayMode displayMode=MoreCombatInfo::DisplayMode::Simple;

    MoreCombatInfo::Configuration::ReadOnlyOptions readOnly{};
    Distance::Snapshot distanceSnapshot{};
    MoreCombatInfo::TextCatalog text{};
    std::string languageError;
    std::vector<MoreCombatInfo::Group> modelCache;
    MoreCombatInfo::DisplayMode cachedMode=MoreCombatInfo::DisplayMode::Simple;
    std::uint64_t cachedSampleAt=0;
    std::uint64_t cachedAgeBucket=0;
    bool cachedLive=false;
    bool modelValid=false;
#ifdef MORE_COMBAT_INFO_UI_TEST
    float lastHudWidth=0,lastHudHeight=0,lastHudScrollMaxY=0;
    float lastHudX=0,lastHudY=0;
    bool lastHudNoDecoration=false,lastHudContentSized=false;
    bool lastHudFits=false;
    bool lastHudVisible=true;
    bool lastDiagnosticNotice=false;
    std::size_t lastHudLines=0;
    float lastHudFontSize=0;
#endif
};
void render(State& state);
void requestStop(State& state) noexcept;
}
