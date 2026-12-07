#include "attack_bonuses.h"
#include <cmath>

namespace CombatMath {
namespace {
Scalar scalar(float v) noexcept {return std::isfinite(v)?Scalar{Error::None,v}:Scalar{};}
Scalar add(Scalar v,float x) noexcept {return v&&std::isfinite(x)?scalar(v.value+x):Scalar{};}
Scalar multiply(Scalar v,float x) noexcept {return v&&std::isfinite(x)?scalar(v.value*x):Scalar{};}
void contextAddition(Scalar& a,Truth present,Truth mode,float factor) noexcept {
    if(present==Truth::Rejected)return;
    if(present==Truth::Unknown){a={};return;}
    if(mode==Truth::Accepted){a=add(a,factor);a=add(a,-1.0f);}
    else if(mode==Truth::Unknown)a={};
}
void contextMultiplication(Scalar& m,Truth present,Truth mode,float factor) noexcept {
    if(present==Truth::Rejected)return;
    if(present==Truth::Unknown){m={};return;}
    if(mode==Truth::Rejected)m=multiply(m,factor);
    else if(mode==Truth::Unknown)m={};
}
}
Scalar stage3AdditiveSeed(int family) noexcept {return family==8?Scalar{Error::None,1}:Scalar{};}
BonusState stage3Seeds(int family,float av,Truth present,Truth additive) noexcept {
    if(family==8)return {1,1};
    if(family!=9)return {};
    const auto a=present==Truth::Accepted?scalar(1):
        (present==Truth::Rejected?scalar(1+av):(av==0?scalar(1):Scalar{}));
    const float m=additive==Truth::Accepted?1:
        (additive==Truth::Rejected?a.value:(a&&a.value==1?1:unknown));
    return {a.value,m};
}
Truth nativeSourceScaleCondition(const SourceScaleGate& g) noexcept {
    Truth result=g.enabled;
    result=conjunction(result,g.sourceIsPlayer?Truth::Rejected:Truth::Accepted);
    result=conjunction(result,g.targetPresent?Truth::Accepted:Truth::Rejected);
    if(!g.targetLookupBypass&&!g.targetIsPlayer)
        result=conjunction(result,g.targetEligibility);
    const auto levels=conjunction(g.sourceOwnerPresent?Truth::Accepted:Truth::Rejected,
                                  g.sourceLevelBoundsPresent?Truth::Accepted:Truth::Rejected);
    return conjunction(result,disjunction(g.levelRuleEnabled,levels));
}
Scalar nativeSourceScale(const SourceScaleSelection& s) noexcept {
    if(s.condition==Truth::Rejected)return scalar(1);
    if(s.condition!=Truth::Accepted||s.selectorKnown!=Truth::Accepted)return {};
    return scalar(s.value);
}
AttackResult attackPrefix(const AttackPrefix& p,const RangeEffect* effects,std::size_t count,bool complete) noexcept {
    AttackResult r{scalar(p.seed.additive),scalar(p.seed.multiplicative),{},
                   scalar(p.seed.multiplicative)};
    r.multiplicative=multiply(r.multiplicative,p.sourceScale);
    r.additive=add(r.additive,p.explosionFactor-1.0f);
    if(p.path==WeaponBonusPath::Unknown){r.additive={};r.multiplicative={};return r;}

    if(p.path==WeaponBonusPath::Bypassed)return r;
    r.multiplicative=multiply(r.multiplicative,p.ep35);
    r.additive=add(r.additive,p.firingFactor-1.0f);
    r.multiplicative=multiply(r.multiplicative,p.weaponIndexFactor);
    r.multiplicative=multiply(r.multiplicative,p.weaponEffectFactor);
    for(float v:{p.apBonus,p.powerBonus,p.proximityBonus,p.receivedBonus,p.stateBonus,p.partBonus,p.consecutiveBonus})r.additive=add(r.additive,v);
    contextAddition(r.additive,p.contextPresent,p.additiveContext,p.contextFactor);
    r.ep167Seed=r.additive;
    if(r.additive)r.additive=predictEntryPoint(r.additive.value,effects,count,complete);
    return r;
}
AttackResult attackSuffix(AttackResult r,const AttackSuffix& p) noexcept {
    if(!std::isfinite(p.sneakFactor)){
        if(p.additiveStealth!=Truth::Rejected)r.additive={};
        if(p.additiveStealth!=Truth::Accepted)r.multiplicative={};
    }else if(p.sneakFactor>1){
        if(p.additiveStealth==Truth::Accepted)r.additive=add(r.additive,p.sneakFactor-1.0f);
        else if(p.additiveStealth==Truth::Rejected)r.multiplicative=multiply(r.multiplicative,p.sneakFactor);
        else {r.additive={};r.multiplicative={};}
    }
    for(float v:{p.pvpFactor,p.attackDamageMult,p.shotCountFactor,p.fsourceFactor,p.targetFactor})r.multiplicative=multiply(r.multiplicative,v);
    contextMultiplication(r.multiplicative,p.contextPresent,p.additiveContext,p.contextFactor);
    if(p.critical==Truth::Rejected)return r;
    if(p.critical==Truth::Unknown){
        if(p.additiveStealth!=Truth::Rejected)r.additive={};
        if(p.additiveStealth!=Truth::Accepted)r.multiplicative={};
        return r;
    }
    if(p.additiveStealth==Truth::Accepted)r.additive=add(r.additive,(p.criticalFactor-1.0f)*p.criticalAmplitude);
    else if(p.additiveStealth==Truth::Rejected)r.multiplicative=multiply(r.multiplicative,p.criticalFactor*p.criticalAmplitude);
    else {r.additive={};r.multiplicative={};}
    return r;
}
}
