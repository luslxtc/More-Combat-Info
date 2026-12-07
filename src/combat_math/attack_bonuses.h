#pragma once
#include "conditions.h"

namespace CombatMath {

Scalar stage3AdditiveSeed(int weaponFamily) noexcept;

BonusState stage3Seeds(int weaponFamily,float familyAv,Truth context90Present,Truth additiveMelee) noexcept;

struct SourceScaleGate {
    Truth enabled=Truth::Unknown;
    bool sourceIsPlayer=false;
    bool targetPresent=false;
    bool targetIsPlayer=false;
    bool targetLookupBypass=false;
    Truth targetEligibility=Truth::Unknown;
    Truth levelRuleEnabled=Truth::Unknown;
    bool sourceOwnerPresent=false;
    bool sourceLevelBoundsPresent=false;
};
Truth nativeSourceScaleCondition(const SourceScaleGate&) noexcept;
struct SourceScaleSelection {
    Truth condition=Truth::Unknown;
    Truth selectorKnown=Truth::Unknown;
    float value=unknown;
};

Scalar nativeSourceScale(const SourceScaleSelection&) noexcept;

enum class WeaponBonusPath { Unknown, Standard, Bypassed };
struct AttackPrefix {
    BonusState seed{};
    WeaponBonusPath path=WeaponBonusPath::Unknown;

    float sourceScale=unknown;
    float explosionFactor=unknown;
    float ep35=unknown,firingFactor=unknown,weaponIndexFactor=unknown,weaponEffectFactor=unknown;
    float apBonus=unknown,powerBonus=unknown,proximityBonus=unknown,receivedBonus=unknown;
    float stateBonus=unknown,partBonus=unknown,consecutiveBonus=unknown;
    Truth additiveContext=Truth::Unknown;
    Truth contextPresent=Truth::Unknown;
    float contextFactor=unknown;
};
struct AttackResult {
    Scalar additive{},multiplicative{},ep167Seed{},multiplicativeSeed{};
    explicit operator bool() const noexcept {return additive&&multiplicative;}
};

AttackResult attackPrefix(const AttackPrefix&,const RangeEffect*,std::size_t,bool complete) noexcept;

struct AttackSuffix {
    float sneakFactor=unknown;
    Truth additiveStealth=Truth::Unknown;
    float pvpFactor=unknown,attackDamageMult=unknown,shotCountFactor=unknown;
    float fsourceFactor=unknown,targetFactor=unknown;
    Truth additiveContext=Truth::Unknown;
    Truth contextPresent=Truth::Unknown;
    float contextFactor=unknown;
    Truth critical=Truth::Unknown;
    float criticalFactor=unknown,criticalAmplitude=unknown;
};
AttackResult attackSuffix(AttackResult,const AttackSuffix&) noexcept;
}
