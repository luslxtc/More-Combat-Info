#pragma once
#include "../combat_math/attack_snapshot.h"
#include "../combat_math/conditions.h"
#include "../damage_retention/retention.h"
#include "../runtime/read_only_memory.h"
#include <string>

namespace AttackPrediction {

void configureGuardLog(const std::wstring& directory,const std::wstring& fallbackDirectory={}) noexcept;
#ifdef MORE_DIAGNOSTICS_TEST

struct GuardLogPaths { std::wstring guards,ep167,res01; };
GuardLogPaths guardLogPathsForTest() noexcept;
#endif

Snapshot sample(const ReadOnly::Reader&,ReadOnly::Address module,
                ReadOnly::Address player,ReadOnly::Address target,std::uint32_t targetId) noexcept;
struct EstimateContext {
    ReadOnly::Address vats=0;
    std::uint32_t selectionIndex=0,selectionSlot=0;

    bool ordinaryRanged=true,direct=true,explosive=false,observedEvent=false,bash=false;

    bool trace=false;
    CombatMath::Truth sneak=CombatMath::Truth::Unknown,critical=CombatMath::Truth::Unknown;
    float sneakFactor=CombatMath::unknown,criticalFactor=CombatMath::unknown;
    CombatMath::Truth attackContextPresent=CombatMath::Truth::Unknown;
    float attackContextFactor=CombatMath::unknown;
};

Estimate estimate(const ReadOnly::Reader&,ReadOnly::Address module,
                  ReadOnly::Address player,ReadOnly::Address target,std::uint32_t targetId,
                  const EstimateContext&) noexcept;
Weakpoint weakpoint(const ReadOnly::Reader&,ReadOnly::Address module,
                    ReadOnly::Address player,ReadOnly::Address target,std::uint32_t targetId,
                    const EstimateContext&) noexcept;

Incoming incoming(const ReadOnly::Reader&,ReadOnly::Address module,
                  ReadOnly::Address player,ReadOnly::Address target,std::uint32_t targetId,
                  const EstimateContext&) noexcept;

void finalizeDamage(Snapshot&,float rangeRetention,std::uint32_t projectiles,
                    bool rangeReady,Code rangeCode) noexcept;
bool rangeIdentityReady(const DamageRetention::Snapshot&,const Incoming&) noexcept;
void invalidateDamage(Snapshot&,Code) noexcept;
void invalidate(Incoming&,Code) noexcept;
void issues(const Estimate&,char* text,std::size_t size) noexcept;
const char* code(Code) noexcept;
const char* reason(Code) noexcept;
const char* resistanceObservationName(ResistanceObservation) noexcept;
const char* resistanceStageName(ResistanceStage) noexcept;
}
