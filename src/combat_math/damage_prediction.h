#pragma once
#include "perk_range.h"
#include <array>
#include <cstdint>

namespace CombatMath {

struct BonusState {float additive=unknown,multiplicative=unknown;};
enum class BonusMode { Additive, Multiplicative };
bool applyAttackFactor(BonusState&,float factor,BonusMode) noexcept;

Scalar typedDamage(float applicationBase,BonusState,float damageTypeActorValue) noexcept;
struct EffectList {const RangeEffect* entries=nullptr;std::size_t count=0;bool complete=false;};
struct BodyPartContext {
    bool enabled=false,sourcePresent=false,targetPlayer=false,sourcePlayer=false;
    std::uint32_t partIndex=0;
    float playerMultiplier=unknown;
};

Scalar bodyPartMultiplier(float raw,BodyPartContext,EffectList ep204,EffectList ep196) noexcept;

struct ArmorParameters {
    float damageFactor=unknown,damageBase=unknown,armorFactor=unknown,armorBase=unknown;
    float exponent=unknown,maxReduction=unknown,minReduction=unknown;
    bool squarePower=false;
};
enum class ArmorMode { Power, Percentage };
constexpr ArmorMode armorModeFromAvInfo(std::uint32_t flags,std::uint32_t valueKind,bool knownPowerFamily) noexcept {
    return !(flags&(1u<<24))&&valueKind==4&&knownPowerFamily?ArmorMode::Power:ArmorMode::Percentage;
}

struct ResolvedResistance {float value=unknown;};
struct ArmorResult {
    Error error=Error::InvalidInput;
    float reduction=unknown,retention=unknown;
    explicit operator bool() const noexcept {return error==Error::None;}
};
ArmorResult armor(float incomingDamage,ResolvedResistance,ArmorMode,const ArmorParameters&) noexcept;

struct DamageChannel {
    float beforeArmor=unknown,incomingMultiplier=unknown,typeMultiplier=unknown;
    ResolvedResistance resistance{};
    ArmorMode mode=ArmorMode::Power;
    ArmorParameters parameters{};
    bool contributesToHealth=true;
};
struct ChannelResult {
    Error error=Error::InvalidInput;
    float armorRetention=unknown,afterArmor=unknown,modeledDamage=unknown;
    explicit operator bool() const noexcept {return error==Error::None;}
};
ChannelResult predictChannel(const DamageChannel&,float rangeRetention,float projectileNormalization) noexcept;
struct MixedDamage {
    Error error=Error::InvalidInput;
    float beforeArmor=unknown,afterArmor=unknown,modeledDamage=unknown,armorRetention=unknown;
    explicit operator bool() const noexcept {return error==Error::None;}
};

MixedDamage predictMixed(const DamageChannel*,std::size_t,float rangeRetention,float projectileNormalization) noexcept;

enum class PredictionStatus { Ready, Estimate, Unknown };
enum class DamageMergeGroup { Independent, Physical };
enum class ImmunityState { NotModeled, Susceptible, Immune, Unknown };
struct DamageBucketSpec {
    std::uint32_t typeId=0;
    float base=unknown,damageTypeActorValue=unknown,bodyPartMultiplier=1;
    bool contributesToHealth=true;
    DamageMergeGroup mergeGroup=DamageMergeGroup::Independent;
    bool armorBypass=false;

    float resistanceAfterEp37=unknown;
    ArmorMode mode=ArmorMode::Percentage;
    ArmorParameters parameters{};
    float incomingMultiplier=1,typeMultiplier=1;
    ImmunityState immunity=ImmunityState::NotModeled;

    bool estimated=false;
};
struct DamageBucketPrediction {
    std::uint32_t typeId=0;
    Error error=Error::InvalidInput;
    float damage=unknown,resistanceAfterEp37=unknown,armorRetention=unknown;
    float beforeArmor=unknown,afterArmor=unknown,postIncoming=unknown;
    float perProjectile=unknown,allProjectiles=unknown;
    bool physicalMerged=false,bypassedArmor=false;
    bool damageReady=false,armorReady=false,postIncomingReady=false,projectileReady=false;
};
struct DamageChainInput {
    const DamageBucketSpec* buckets=nullptr;
    std::size_t count=0;
    float additive=unknown,multiplicative=unknown;
    bool rangeReady=false;
    float rangeRetention=unknown;
    std::uint32_t projectiles=0;
};
struct DamageChainResult {
    Error error=Error::InvalidInput;
    PredictionStatus status=PredictionStatus::Unknown;
    bool beforeArmorReady=false,afterArmorReady=false,postIncomingReady=false,projectileReady=false;
    bool estimated=false,containsNonHealth=false,immunityNotModeled=false;
    float beforeArmor=unknown,afterArmor=unknown,postIncoming=unknown;
    float perProjectile=unknown,allProjectiles=unknown;
    float armorRetention=unknown;
    std::array<DamageBucketPrediction,64> buckets{};
    std::size_t bucketCount=0;
};

DamageChainResult predictDamageChain(const DamageChainInput&) noexcept;
}
