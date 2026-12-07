#include "attack_prediction.h"
#include <cstddef>
#include <cstdio>

namespace AttackPrediction {
void issues(const Estimate& e,char* text,std::size_t size) noexcept {
    if(!size)return;text[0]=0;std::size_t used=0;
    for(unsigned i=1;i<=static_cast<unsigned>(Code::Invalid);++i){if(!(e.issues&(1ull<<i)))continue;
        const int n=std::snprintf(text+used,size-used,"%s%s",used?" / ":"",code(static_cast<Code>(i)));if(n<0||static_cast<std::size_t>(n)>=size-used)break;used+=static_cast<std::size_t>(n);}
}

const char* code(Code c) noexcept {
    if(c==Code::Ep36)return "EP36";if(c==Code::Ep94)return "EP94";if(c==Code::DamageType)return "D01";if(c==Code::BaseDamage)return "D02";
    if(c==Code::Resistance)return "RES01";if(c==Code::Penetration)return "EP37";if(c==Code::Projectile)return "PROJ";if(c==Code::Immunity)return "IMM01";if(c==Code::Range)return "R04";if(c==Code::FinalDamage)return "F01";
    switch(c){case Code::Ready:return "OK";case Code::Disabled:return "OFF";case Code::Starting:return "WAIT";case Code::NoPlayer:return "P01";case Code::NoTarget:return "T01";case Code::Weapon:return "W01";case Code::UnsupportedWeapon:return "W02";case Code::Read:return "R01";case Code::Changed:return "R02";case Code::Av:return "AV01";case Code::Seed:return "A01";case Code::Ep35:return "EP35";case Code::Ep167:return "EP167";case Code::Ap:return "AP01";case Code::TargetState:return "T02";case Code::Part:return "W03";case Code::WeaponFactor:return "M01";case Code::SourceFactor:return "M02";case Code::TargetFactor:return "M03";case Code::SourceScale:return "M04";case Code::Context:return "C01";case Code::Budget:return "R03";case Code::Version:return "V01";case Code::Invalid:return "N01";}return "N01";
}
const char* reason(Code c) noexcept {
    if(c==Code::Ep36)return "Target EP36 condition, operation or curve unresolved";
    if(c==Code::Ep94)return "Target EP94 condition, operation or curve unresolved";
    if(c==Code::DamageType)return "Weapon damage-type identity, list or resistance AV unavailable";
    if(c==Code::BaseDamage)return "Base damage level, curve, keyword gate or type injection unresolved";
    if(c==Code::Resistance)return "Target effective resistance or armor parameters unavailable";
    if(c==Code::Penetration)return "Target EP37 candidate list, condition, operation or value unavailable";
    if(c==Code::Projectile)return "Stage-3 projectile count is invalid or unavailable";
    if(c==Code::Immunity)return "Target damage-type immunity is unresolved";
    if(c==Code::Range)return "Stage-3 distance R/N is unavailable";
    if(c==Code::FinalDamage)return "Direct-hit candidate chain has an incomplete or conflicting bucket";
    switch(c){case Code::Ready:return "Supported ordinary-ranged prediction";case Code::Disabled:return "Disabled";case Code::Starting:return "Waiting for background sample";case Code::NoPlayer:return "No verified local player";case Code::NoTarget:return "Select a non-player Actor in VATS";case Code::Weapon:return "Equipped weapon unavailable";case Code::UnsupportedWeapon:return "Weapon discriminator is outside the supported gun profile";case Code::Read:return "Incomplete memory read";case Code::Changed:return "Equipment, target or inputs changed";case Code::Av:return "Total AV unavailable (cache/derived/encoded input)";case Code::Seed:return "H+90 seed is unresolved unless MeleeDamage is provably zero";case Code::Ep35:return "EP35 condition, operation or curve unresolved";case Code::Ep167:return "EP167 condition, operation or curve unresolved";case Code::Ap:return "AP damage input unavailable";case Code::TargetState:return "Target-state or near/far bonus unresolved";case Code::Part:return "Part-dependent A needs an explicit body-part input";case Code::WeaponFactor:return "Weapon curve needs an attack-index input";case Code::SourceFactor:return "Fsource multiplier uses an unsupported provider";case Code::TargetFactor:return "Target late multiplier is not supported";case Code::SourceScale:return "Native sourceScale condition, selector or value unresolved";case Code::Context:return "Condition or attack context is unsupported";case Code::Budget:return "Bounded read budget exceeded";case Code::Version:return "Unsupported game image/version";case Code::Invalid:return "Nonfinite or incomplete calculation";}return "Unavailable";
}
const char* resistanceObservationName(ResistanceObservation value) noexcept {
    switch(value){case ResistanceObservation::NotRead:return "NOT_READ";case ResistanceObservation::Ready:return "READY";
    case ResistanceObservation::Zero:return "ZERO";case ResistanceObservation::Unknown:return "UNKNOWN";
    case ResistanceObservation::Error:return "ERROR";case ResistanceObservation::NotApplicable:return "N/A";}
    return "UNKNOWN";
}
const char* resistanceStageName(ResistanceStage value) noexcept {
    switch(value){
    case ResistanceStage::Applicability:return "applicability";
    case ResistanceStage::TypeResistanceAv:return "type_resistance_av";
    case ResistanceStage::AvifIdentity:return "avif_identity";
    case ResistanceStage::Family:return "resistance_family";
    case ResistanceStage::ArmorMode:return "armor_mode";
    case ResistanceStage::ArmorParameters:return "armor_parameters";
    case ResistanceStage::GateResistanceLevel:return "gate_resistance_level";
    case ResistanceStage::NormalizedLevel:return "normalized_level";
    case ResistanceStage::PrimaryTemplate:return "primary_template";
    case ResistanceStage::SecondaryTemplate:return "secondary_template";
    case ResistanceStage::MatchingEffects:return "matching_effects";
    case ResistanceStage::EquipmentContribution:return "equipment_contribution";
    case ResistanceStage::SourceScale:return "source_scale";
    case ResistanceStage::TargetAvFallback:return "target_av_fallback";
    case ResistanceStage::BeforeEp37:return "before_ep37";
    case ResistanceStage::Ep37Candidates:return "ep37_candidates";
    case ResistanceStage::Ep37Fold:return "ep37_fold";
    case ResistanceStage::ArmorRetention:return "armor_retention";
    }
    return "unknown";
}
}
