#include "damage_prediction.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace CombatMath {
bool applyAttackFactor(BonusState& s,float factor,BonusMode mode) noexcept {
    if(!std::isfinite(s.additive)||!std::isfinite(s.multiplicative)||!std::isfinite(factor))return false;
    auto next=s;
    if(mode==BonusMode::Additive)next.additive+=(factor-1.0f);
    else if(mode==BonusMode::Multiplicative)next.multiplicative*=factor;
    else return false;
    if(!std::isfinite(next.additive)||!std::isfinite(next.multiplicative))return false;
    s=next;return true;
}
Scalar typedDamage(float base,BonusState s,float q) noexcept {
    if(!std::isfinite(base)||!std::isfinite(s.additive)||!std::isfinite(s.multiplicative)||!std::isfinite(q))return {};
    float result=q+s.additive;result*=s.multiplicative;result*=base;
    if(!std::isfinite(result))return {Error::NonfiniteResult};
    return {Error::None,result};
}
Scalar bodyPartMultiplier(float raw,BodyPartContext c,EffectList source,EffectList target) noexcept {
    if(!c.enabled)return {Error::None,1};
    if(!std::isfinite(raw)||c.partIndex>25)return {};
    float value=raw;
    if(value>1&&c.sourcePresent){const auto r=foldEntryPoint(value,source.entries,source.count,source.complete);if(!r)return r;value=r.value;}
    const auto r=foldEntryPoint(value,target.entries,target.count,target.complete);if(!r)return r;value=r.value;
    if(c.targetPlayer){
        if(!std::isfinite(c.playerMultiplier))return {};
        value*=c.playerMultiplier;
        if(c.partIndex==1&&c.sourcePresent&&c.sourcePlayer)value=1;
    }
    if(!std::isfinite(value))return {Error::NonfiniteResult};
    return {Error::None,value};
}
ArmorResult armor(float damage,ResolvedResistance r,ArmorMode mode,const ArmorParameters& p) noexcept {
    if(!std::isfinite(damage)||!std::isfinite(r.value))return {};

    if(mode==ArmorMode::Percentage||(mode==ArmorMode::Power&&damage<=0)){
        const float reduction=std::min(std::max(r.value,0.0f)*0.01f,1.0f);
        return {Error::None,reduction,1.0f-reduction};
    }
    if(mode!=ArmorMode::Power)return {};
    for(float v:{p.damageFactor,p.damageBase,p.armorFactor,p.armorBase,p.exponent,p.maxReduction,p.minReduction})if(!std::isfinite(v))return {};
    if(p.minReduction<0||p.maxReduction>1||p.minReduction>p.maxReduction)return {};
    float reduction=0;
    if(r.value>0||p.armorBase>0){
        float denominator=p.armorFactor*r.value;denominator+=p.armorBase;
        float power=0;
        if(denominator!=0){
            float numerator=p.damageFactor*damage;numerator+=p.damageBase;
            if(!std::isfinite(numerator)||!std::isfinite(denominator))return {Error::NonfiniteResult};
            power=std::pow(numerator/denominator,p.exponent);
            if(p.squarePower)power*=power;
        }
        if(!std::isfinite(power))return {Error::NonfiniteResult};
        reduction=1.0f-power;
    }
    reduction=std::min(p.maxReduction,reduction);reduction=std::max(reduction,p.minReduction);
    return {Error::None,reduction,1.0f-reduction};
}
ChannelResult predictChannel(const DamageChannel& c,float range,float normalization) noexcept {
    if(!std::isfinite(c.beforeArmor)||c.beforeArmor<0||!std::isfinite(c.incomingMultiplier)||!std::isfinite(c.typeMultiplier)||!std::isfinite(range)||!std::isfinite(normalization)||c.incomingMultiplier<0||c.typeMultiplier<0||range<0||normalization<=0)return {};
    const auto a=armor(c.beforeArmor,c.resistance,c.mode,c.parameters);if(!a)return {a.error};
    const float after=c.beforeArmor*a.retention;
    float value=c.incomingMultiplier*c.typeMultiplier;value*=after;value*=(range/normalization);
    if(!std::isfinite(after)||!std::isfinite(value))return {Error::NonfiniteResult};
    return {Error::None,a.retention,after,value};
}
MixedDamage predictMixed(const DamageChannel* channels,std::size_t count,float range,float normalization) noexcept {
    if(!channels||!count||count>64)return {};
    float before=0,after=0,modeled=0;
    for(std::size_t i=0;i<count;++i){
        if(!channels[i].contributesToHealth)continue;
        const auto r=predictChannel(channels[i],range,normalization);if(!r)return {r.error};
        before+=channels[i].beforeArmor;after+=r.afterArmor;modeled+=r.modeledDamage;
    }
    if(!std::isfinite(before)||!std::isfinite(after)||!std::isfinite(modeled))return {Error::NonfiniteResult};
    if(before<=0)return {};
    return {Error::None,before,after,modeled,after/before};
}
namespace {
bool sameArmor(const DamageBucketSpec& a,const DamageBucketSpec& b) noexcept {
    if(a.armorBypass!=b.armorBypass||a.mode!=b.mode)return false;
    if(a.armorBypass&&b.armorBypass)return true;
    if(std::isnan(a.resistanceAfterEp37)||std::isnan(b.resistanceAfterEp37)||
       a.resistanceAfterEp37!=b.resistanceAfterEp37)return false;
    if(a.mode==ArmorMode::Percentage)return true;
    if(a.parameters.squarePower!=b.parameters.squarePower)return false;
    for(float v:{a.parameters.damageFactor,a.parameters.damageBase,a.parameters.armorFactor,
                 a.parameters.armorBase,a.parameters.exponent,a.parameters.maxReduction,
                 a.parameters.minReduction})
        if(std::isnan(v))return false;
    return a.parameters.damageFactor==b.parameters.damageFactor&&
           a.parameters.damageBase==b.parameters.damageBase&&
           a.parameters.armorFactor==b.parameters.armorFactor&&
           a.parameters.armorBase==b.parameters.armorBase&&
           a.parameters.exponent==b.parameters.exponent&&
           a.parameters.maxReduction==b.parameters.maxReduction&&
           a.parameters.minReduction==b.parameters.minReduction;
}
Error firstError(Error current,Error next) noexcept {return current==Error::InvalidInput?next:current;}
}
DamageChainResult predictDamageChain(const DamageChainInput& input) noexcept {
    DamageChainResult out{};
    if(!input.buckets||!input.count||input.count>out.buckets.size()||
       !std::isfinite(input.additive)||!std::isfinite(input.multiplicative)||
       input.multiplicative<0)return out;
    DamageBucketSpec prepared[64]{};
    std::size_t count=0;
    auto merge=[&](const DamageBucketSpec& source,float damage)->DamageBucketSpec& {
        for(std::size_t i=0;i<count;++i)if(prepared[i].typeId==source.typeId){
            auto& value=prepared[i];
            if(value.mergeGroup!=source.mergeGroup||value.armorBypass!=source.armorBypass||
               value.contributesToHealth!=source.contributesToHealth||
               value.immunity!=source.immunity||value.mode!=source.mode||
               value.incomingMultiplier!=source.incomingMultiplier||
               value.typeMultiplier!=source.typeMultiplier||
               !sameArmor(value,source))
                throw Error::InvalidInput;
            value.base+=damage;
            value.damageTypeActorValue=source.damageTypeActorValue;
            value.bodyPartMultiplier=source.bodyPartMultiplier;
            value.estimated=value.estimated||source.estimated;
            return value;
        }
        if(count>=out.buckets.size())throw Error::InvalidInput;
        prepared[count]=source;prepared[count].base=damage;return prepared[count++];
    };
    try {
        for(std::size_t i=0;i<input.count;++i){
            const auto& source=input.buckets[i];
            if(!source.typeId||!std::isfinite(source.base)||source.base<0||
               !std::isfinite(source.damageTypeActorValue)||
               !std::isfinite(source.bodyPartMultiplier)||source.bodyPartMultiplier<0){
                out.error=firstError(out.error,Error::InvalidInput);return out;
            }
            if(source.immunity==ImmunityState::Unknown){
                out.error=firstError(out.error,Error::InvalidInput);return out;
            }
            const auto typed=typedDamage(source.base,{input.additive,input.multiplicative},source.damageTypeActorValue);
            if(!typed){out.error=firstError(out.error,typed.error);return out;}
            float damage=typed.value*source.bodyPartMultiplier;
            if(source.immunity==ImmunityState::Immune)damage=0;
            if(!std::isfinite(damage)||damage<0){
                out.error=firstError(out.error,Error::NonfiniteResult);return out;
            }
            try {
                auto sourceCopy=source;sourceCopy.base=damage;
                merge(sourceCopy,damage);
            }catch(Error error){out.error=firstError(out.error,error);return out;}
        }
    }catch(Error error){out.error=firstError(out.error,error);}
    out.bucketCount=count;
    bool damageReady=true;
    for(std::size_t i=0;i<count;++i){
        out.buckets[i].typeId=prepared[i].typeId;
        out.buckets[i].damage=prepared[i].base;
        out.buckets[i].damageReady=std::isfinite(prepared[i].base)&&prepared[i].base>=0;
        out.buckets[i].error=out.buckets[i].damageReady?Error::None:Error::NonfiniteResult;
        damageReady=damageReady&&out.buckets[i].damageReady;
        out.estimated=out.estimated||prepared[i].estimated;
        out.immunityNotModeled=out.immunityNotModeled||prepared[i].immunity==ImmunityState::NotModeled;
        out.containsNonHealth=out.containsNonHealth||!prepared[i].contributesToHealth;
    }
    if(!damageReady){out.error=firstError(out.error,Error::NonfiniteResult);return out;}
    out.beforeArmor=0;out.beforeArmorReady=true;
    for(std::size_t i=0;i<count;++i)if(prepared[i].contributesToHealth){
        out.beforeArmor+=prepared[i].base;
        if(!std::isfinite(out.beforeArmor)){out.beforeArmor=unknown;out.beforeArmorReady=false;out.error=Error::NonfiniteResult;return out;}
    }
    std::array<bool,64> handled{};
    bool afterReady=true,postReady=true;
    float afterTotal=0,postTotal=0;
    auto evaluateGroup=[&](const std::array<std::size_t,64>& members,std::size_t memberCount,bool physical) noexcept {
        float groupDamage=0;
        const DamageBucketSpec* reference=nullptr;
        for(std::size_t i=0;i<memberCount;++i){
            const auto& value=prepared[members[i]];
            groupDamage+=value.base;
            if(value.base>0&&!reference)reference=&value;
        }
        if(!std::isfinite(groupDamage)){afterReady=false;return;}
        float retention=1;ArmorResult armorResult{Error::None,0,1};
        if(reference&&reference->base>0&&!reference->armorBypass){
            armorResult=armor(groupDamage,{reference->resistanceAfterEp37},reference->mode,reference->parameters);
            if(!armorResult){afterReady=false;out.error=firstError(out.error,armorResult.error);return;}
            retention=armorResult.retention;
            if(std::isnan(out.armorRetention))out.armorRetention=retention;
        }
        const float groupAfter=physical?groupDamage*retention:groupDamage*retention;
        for(std::size_t i=0;i<memberCount;++i){
            auto& result=out.buckets[members[i]];const auto& spec=prepared[members[i]];
            result.physicalMerged=physical;result.bypassedArmor=spec.armorBypass;
            result.resistanceAfterEp37=spec.resistanceAfterEp37;
            result.armorRetention=retention;
            if(spec.base==0){
                result.beforeArmor=result.afterArmor=result.postIncoming=0;
                result.armorReady=result.postIncomingReady=true;
                result.error=Error::None;
                continue;
            }
            if(reference&&!sameArmor(*reference,spec)){result.error=Error::InvalidInput;afterReady=false;result.armorReady=false;continue;}
            result.afterArmor=groupDamage>0?groupAfter*(spec.base/groupDamage):0;
            if(!std::isfinite(result.afterArmor)){result.error=Error::NonfiniteResult;afterReady=false;continue;}
            result.beforeArmor=spec.base;result.armorReady=true;result.error=Error::None;
            if(!std::isfinite(spec.incomingMultiplier)||!std::isfinite(spec.typeMultiplier)||
               spec.incomingMultiplier<0||spec.typeMultiplier<0){
                result.error=Error::InvalidInput;postReady=false;continue;
            }
            result.postIncoming=result.afterArmor*spec.incomingMultiplier*spec.typeMultiplier;
            if(!std::isfinite(result.postIncoming)){result.error=Error::NonfiniteResult;postReady=false;continue;}
            result.postIncomingReady=true;
        }
    };
    std::array<std::size_t,64> physicalMembers{};std::size_t physicalCount=0;
    for(std::size_t i=0;i<count;++i)if(prepared[i].mergeGroup==DamageMergeGroup::Physical)physicalMembers[physicalCount++]=i;
    if(physicalCount){evaluateGroup(physicalMembers,physicalCount,true);for(std::size_t i=0;i<physicalCount;++i)handled[physicalMembers[i]]=true;}
    for(std::size_t i=0;i<count;++i)if(!handled[i]){
        std::array<std::size_t,64> one{};one[0]=i;evaluateGroup(one,1,false);
    }
    for(std::size_t i=0;i<count;++i)if(prepared[i].contributesToHealth){
        if(out.buckets[i].armorReady)afterTotal+=out.buckets[i].afterArmor;
        if(out.buckets[i].postIncomingReady)postTotal+=out.buckets[i].postIncoming;
    }
    if(afterReady&&std::isfinite(afterTotal)){
        out.afterArmor=afterTotal;out.afterArmorReady=true;
        if(out.beforeArmor>0)out.armorRetention=afterTotal/out.beforeArmor;
    }
    if(postReady&&out.afterArmorReady&&std::isfinite(postTotal)){out.postIncoming=postTotal;out.postIncomingReady=true;}
    if(!out.postIncomingReady){
        out.estimated=out.estimated||out.immunityNotModeled;
        return out;
    }
    if(!input.rangeReady||!std::isfinite(input.rangeRetention)||input.rangeRetention<0){
        out.error=Error::InvalidInput;return out;
    }
    if(!input.projectiles){out.error=Error::InvalidInput;return out;}
    float per=0,total=0;bool ready=true;
    for(std::size_t i=0;i<count;++i)if(prepared[i].contributesToHealth){
        if(!out.buckets[i].postIncomingReady){ready=false;break;}
        const float single=(out.buckets[i].postIncoming*input.rangeRetention)/static_cast<float>(input.projectiles);
        const float all=single*static_cast<float>(input.projectiles);
        if(!std::isfinite(single)||!std::isfinite(all)){ready=false;break;}
        out.buckets[i].perProjectile=single;out.buckets[i].allProjectiles=all;
        out.buckets[i].projectileReady=true;per+=single;total+=all;
    }
    if(!ready||!std::isfinite(per)||!std::isfinite(total)){
        out.error=Error::NonfiniteResult;out.estimated=out.estimated||out.immunityNotModeled;return out;
    }
    out.perProjectile=per;out.allProjectiles=total;out.projectileReady=true;
    out.estimated=out.estimated||out.immunityNotModeled;
    out.status=out.estimated?PredictionStatus::Estimate:PredictionStatus::Ready;
    out.error=Error::None;
    return out;
}
}
