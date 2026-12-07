#define NOMINMAX
#include "attack_prediction.h"
#include "attack_trace.h"
#include "ep36_policy.generated.h"
#include "../damage_retention/retention.h"
#include "../combat_math/attack_bonuses.h"
#include "../combat_math/damage_prediction.h"
#include <Windows.h>
#undef near
#undef far
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>
#include <vector>
#include "attack_query.h"

namespace AttackPrediction {
using namespace detail;
using namespace query;
namespace {
void recordRetention(Incoming& incoming,const FullDamage& full) noexcept {
    for(unsigned i=0;i<incoming.count;++i){
        auto& type=incoming.types[i];
        auto* trace=traceFor(incoming,type.id);if(!trace)continue;
        if(!type.resistance.applicable){
            resistanceStep(*trace,ResistanceStage::ArmorRetention,ResistanceObservation::NotApplicable,Code::Ready,missing,
                "no known positive pre-armor contribution");
            continue;
        }
        const FullDamageBucket* bucket=nullptr;
        for(unsigned j=0;j<full.count;++j)if(full.buckets[j].typeId==type.id){bucket=&full.buckets[j];break;}
        if(!bucket){
            resistanceStep(*trace,ResistanceStage::ArmorRetention,
                type.resistance.code==Code::Ready?ResistanceObservation::NotRead:failed(type.resistance.code),
                type.resistance.code,missing,type.resistance.code==Code::Ready?
                "resistance resolved; armor retention was not reached by this candidate":reason(type.resistance.code));
            continue;
        }
        if(std::isfinite(bucket->armorRetention)){
            resistanceStep(*trace,ResistanceStage::ArmorRetention,observed(bucket->armorRetention),Code::Ready,
                bucket->armorRetention,bucket->bypassedArmor?"native bypass; retention one":
                (bucket->physicalMerged?"physical/DamageResist group retention after merged D":"typed channel retention"));
        }else{
            const auto code=bucket->code==Code::Ready?type.resistance.code:bucket->code;
            resistanceStep(*trace,ResistanceStage::ArmorRetention,failed(code),code,missing,
                reason(code));
        }
    }
    updateResistancePrimary(incoming);
}
struct ResistanceLogScope {
    Snapshot& value;
    ~ResistanceLogScope(){recordRetention(value.incoming,value.fullDamage);saveResLog(value);}
};
}

Weakpoint weakpoint(const ReadOnly::Reader& source,A base,A player,A target,unsigned targetId,const EstimateContext& c) noexcept {
    Weakpoint out{};out.targetId=targetId;Snapshot telemetry{};telemetry.targetId=targetId;
    if(!player||!target||!targetId||!c.vats){out.multiplier.code=!player?Code::NoPlayer:Code::NoTarget;out.detail="No active VATS Actor/part";return out;}
    try {
        need(ReadOnly::range(base,imageSize)&&ptr(player)&&ptr(target),Code::Read);
        Reads r{source,telemetry,"weakpoint"};
        const auto ph=r.block<0x28>(player),th=r.block<0x28>(target);
        need(at<A>(ph.data(),0)==base+Rva::rf3d2bc2b77ef&&ph[0x26]==0xB9,Code::NoPlayer);
        need(th[0x26]==0x55&&at<unsigned>(th.data(),0x20)==targetId,Code::NoTarget);
        out.detail="Equipped weapon";const auto w=DamageRetention::equipped(r,base,player);need(w.status==DamageRetention::Status::Ready,Code::Weapon);
        telemetry.weaponId=w.id;out.weapon=w.weapon;out.instance=w.instance;out.weaponId=w.id;
        Query q{r,base,player,target,w.weapon,w.instance,{}};A part=0;
        out.detail="VATS / BPTD part mapping";out.part=selectedPart(q,c,&part);
        out.detail="Part multiplier / AVIF";out.raw=r.get<float>(part+0xA0);need(std::isfinite(out.raw),Code::Part);
        const A partAv=r.get<A>(part+0x120);if(partAv)q.form(partAv,Rva::r7c537a9648c5,0x78);
        out.detail="Native part disable switch";out.disabled=r.get<unsigned char>(base+Rva::r237e5c460a0f+0x10);need(out.disabled<=1,Code::Context);
        CombatMath::BodyPartContext context{};context.enabled=out.disabled==0;context.sourcePresent=true;context.sourcePlayer=true;context.partIndex=out.part;
        Query::Effects sourceEffects{},targetEffects{};
        if(context.enabled){
            if(out.raw>1){
                out.detail="Source EP204 / conditions";q.objects={player,target,w.weapon,partAv};q.kinds={0,0,1,2};q.contextCount=4;q.effectOwner=player;
                sourceEffects=q.effects(204,"Mod Weak Body Part Damage Mult");
            }
            out.detail="Target EP196 / conditions";q.objects={target,partAv,0,0};q.kinds={0,2,2,2};q.contextCount=2;q.effectOwner=target;
            targetEffects=q.effects(196,"Mod Body Part Damage Mult");
        }
        out.detail="EP204 / EP196 value or condition unavailable";
        out.afterEp204=out.raw;
        if(context.enabled&&out.raw>1){
            const auto sourceValue=CombatMath::predictEntryPoint(out.raw,sourceEffects.rows.data(),sourceEffects.count,true);
            need(static_cast<bool>(sourceValue),Code::Context);out.afterEp204=sourceValue.value;
        }
        const auto value=CombatMath::bodyPartMultiplier(out.raw,context,{sourceEffects.rows.data(),sourceEffects.count,true},{targetEffects.rows.data(),targetEffects.count,true});need(static_cast<bool>(value),Code::Context);
        out.afterEp196=value.value;
        out.detail="Inputs/selection changed";r.verify();const auto again=DamageRetention::equipped(r,base,player);
        need(again.status==DamageRetention::Status::Ready&&again.weapon==w.weapon&&again.instance==w.instance&&again.item==w.item,Code::Changed);
        out.multiplier={value.value,Code::Ready};out.detail=context.enabled?"Selected VATS part prediction; not an observed hit":"Native body-part stage disabled";
    }catch(const Failure& f){out.multiplier={missing,f.code};}catch(...){out.multiplier={missing,Code::Read};}
#ifdef MORE_COMBAT_INFO_BUILD

    out.reads=telemetry.reads;out.bytes=telemetry.bytes;out.diagnostics=telemetry.diagnostics;
#endif
    return out;
}

void invalidate(Incoming& out,Code error) noexcept {
    out.ep36.verified=false;
    out.multiplier={missing,error};out.typesCode=out.resistanceCode=error;
    out.resistanceReady=out.resistanceBypassed=out.resistanceNotRequired=0;
    for(auto& type:out.types){
        type.code=error;type.channel.incomingMultiplier=type.channel.typeMultiplier=missing;
        type.resistance.state=DamageInputState::Unknown;type.resistance.code=error;
        type.resistance.beforeEp37=type.resistance.afterEp37=type.resistance.sourceScale=missing;
        if(auto* trace=traceFor(out,type.id)){*trace={};resistanceStep(*trace,ResistanceStage::Applicability,failed(error),error,missing,reason(error));}
    }
    out.resistancePrimaryCode=error;out.resistancePrimaryState=failed(error);
    out.resistancePrimaryStage=ResistanceStage::Applicability;out.resistancePrimaryType=0;
    out.resistancePrimaryReason.fill(0);std::snprintf(out.resistancePrimaryReason.data(),out.resistancePrimaryReason.size(),"%s",reason(error));
    out.damage.state=DamageInputState::Unknown;out.damage.gateCode=error;
    out.damage.defaultBase={missing,DamageInputState::Unknown,error,ActorValueInputState::Unavailable,false};
    out.damage.defaultQ={missing,DamageInputState::Unknown,error,ActorValueInputState::Unavailable,false};
    for(auto& type:out.damage.types){
        type.state=DamageInputState::Unknown;type.baseCode=error;
        type.rowBase=type.injectedBase=type.base=missing;
        type.rowReady=false;type.injectionReady=false;
        type.q={missing,DamageInputState::Unknown,error,ActorValueInputState::Unavailable,false,false};
    }
}

Incoming incoming(const ReadOnly::Reader& source,A base,A player,A target,unsigned targetId,const EstimateContext& c) noexcept {
    Incoming out{};out.module=base;out.player=player;out.target=target;out.targetId=targetId;Snapshot telemetry{};telemetry.targetId=targetId;
    if(!player||!target||!targetId){invalidate(out,!player?Code::NoPlayer:Code::NoTarget);return out;}
    try {
        need(c.ordinaryRanged&&c.direct&&!c.explosive&&!c.bash&&
             (!c.observedEvent||(c.sneak==Truth::Rejected&&c.critical==Truth::Rejected)),Code::Context);
        need(ReadOnly::range(base,imageSize)&&ptr(player)&&ptr(target),Code::Read);
        Reads r{source,telemetry,"target incoming"};
        const auto ph=r.block<0x28>(player),th=r.block<0x28>(target);
        need(at<A>(ph.data(),0)==base+Rva::rf3d2bc2b77ef&&ph[0x26]==0xB9,Code::NoPlayer);

        need(at<A>(th.data(),0)>=base&&at<A>(th.data(),0)<base+imageSize&&
             th[0x26]==0x55&&at<unsigned>(th.data(),0x20)==targetId,Code::NoTarget);
        const auto w=DamageRetention::equipped(r,base,player);need(w.status==DamageRetention::Status::Ready,w.status==DamageRetention::Status::Changed?Code::Changed:Code::Weapon);telemetry.weaponId=w.id;
        out.weapon=w.weapon;out.instance=w.instance;
        if(c.trace||resistanceLogEnabled())out.resistanceTrace=std::make_shared<ResistanceTraceSet>();
        need(r.get<signed char>(w.weapon+0x3C3)==9,Code::UnsupportedWeapon);
        Query q{r,base,player,target,w.weapon,w.instance,{}};
        out.damage=q.damageInputs(w);
        q.objects={target,player,w.weapon,0};q.kinds={0,0,1,2};q.contextCount=3;q.effectOwner=target;
        q.ep36Trace=&out.ep36;
        auto evaluate=[&](unsigned index,const char* name,Code error,ResistanceEp94Trace* ep94Diagnostic=nullptr,
                          bool evaluateActorCurves=false,A curveActor=0)->Value{
            try {
                Section scope(telemetry.diagnostics,name);
                if(ep94Diagnostic)q.contextCount=4;
                const auto e=q.effects(index,name,nullptr,evaluateActorCurves,curveActor,nullptr,ep94Diagnostic);
                const auto v=CombatMath::predictEntryPoint(1,e.rows.data(),e.count,true);
                if(ep94Diagnostic){
                    ep94Diagnostic->seed=1;ep94Diagnostic->result=v.value;ep94Diagnostic->foldError=v.error;
                    ep94Diagnostic->foldCaptured=true;ep94Diagnostic->code=v?Code::Ready:Code::Ep94;
                    const char* foldReason=v?nullptr:CombatMath::reason(v.error);
                    float cumulative=1;
                    for(unsigned i=0;i<e.count&&i<ep94Diagnostic->candidates.size();++i){
                        auto& candidate=ep94Diagnostic->candidates[i];
                        const auto step=CombatMath::predictEntryPoint(cumulative,&e.rows[i],1,true);
                        candidate.reached=static_cast<bool>(step);
                        candidate.foldedValue=step.value;
                        if(!step){
                            candidate.code=Code::Ep94;
                            if(!candidate.reason[0])
                                std::snprintf(candidate.reason.data(),candidate.reason.size(),"%s",CombatMath::reason(step.error));
                            foldReason=candidate.reason.data();
                            break;
                        }
                        cumulative=step.value;
                    }
                    if(foldReason)std::snprintf(ep94Diagnostic->reason.data(),ep94Diagnostic->reason.size(),"%s",foldReason);
                }
                need(static_cast<bool>(v)&&v.value>=0,error);return {v.value,Code::Ready};
            }catch(const Failure& f){
                if(ep94Diagnostic){
                    ep94Diagnostic->complete=false;ep94Diagnostic->foldCaptured=true;
                    ep94Diagnostic->code=f.code==Code::Read?Code::Read:Code::Ep94;
                    if(!ep94Diagnostic->reason[0])
                        std::snprintf(ep94Diagnostic->reason.data(),ep94Diagnostic->reason.size(),"%s",f.detail?f.detail:reason(f.code));
                }
                if(fatal(f))throw;return {missing,f.code==Code::Read?Code::Read:error};
            }
        };

        out.multiplier=evaluate(36,"Mod Incoming Weapon Damage",Code::Ep36);
        std::array<A,65> types{};unsigned count=0;
        try {
            Section scope(telemetry.diagnostics,"Damage types");
            auto append=[&](A type){
                need(ptr(type),Code::DamageType);
                if(std::find(types.begin(),types.begin()+count,type)!=types.begin()+count)return;
                need(count<types.size(),Code::DamageType);
                const auto h=r.block<0x28>(type);const unsigned id=at<unsigned>(h.data(),0x20);
                need(at<A>(h.data(),0)==base+Rva::r7c515fc76ff7&&id!=0,Code::DamageType);
                for(unsigned i=0;i<count;++i)need(out.types[i].id!=id,Code::DamageType);
                types[count]=type;out.types[count++].id=id;
            };
            append(r.get<A>(base+Rva::rbcad49291fce));
            const A table=r.get<A>(w.instance+0xE8);
            if(table){
                need(ptr(table),Code::DamageType);const auto h=r.block<20>(table);
                const A rows=at<A>(h.data(),0);const unsigned n=at<unsigned>(h.data(),16);
                need(n<=64&&(!n||ptr(rows)),Code::DamageType);
                r.rows<24>(rows,n,[&](const unsigned char* row,A){append(at<A>(row,0));});
            }
            out.count=count;out.typesCode=Code::Ready;
        }catch(const Failure& f){if(fatal(f))throw;out.count=0;out.typesCode=f.code==Code::Read?Code::Read:Code::DamageType;}
        Query::Effects ep37{};bool ep37Ready=false;out.resistanceCode=out.count?Code::Ready:out.typesCode;
        try {
            q.objects={player,w.weapon,target,0};q.kinds={0,1,0,2};q.effectOwner=player;
            const unsigned char contexts=r.get<unsigned char>(base+Rva::r6a0dbf562da1+37*32+8);
            need(contexts&&contexts<=4,Code::Penetration,"EP37 context count unsupported");q.contextCount=contexts;
            ep37=q.effects(37,"Mod Target Damage Resistance",nullptr,true,player,&out.ep37);ep37Ready=true;
        }catch(const Failure& f){
            if(fatal(f))throw;ep37Ready=false;
            if(out.resistanceCode==Code::Ready)out.resistanceCode=f.code==Code::Read?Code::Read:Code::Penetration;
        }
        auto requiresResistance=[&](unsigned id){
            bool found=false;
            if(id==out.damage.defaultTypeId){
                found=true;
                if(!std::isfinite(out.damage.defaultBase.value)||out.damage.defaultBase.value!=0)return true;
            }
            for(unsigned i=0;i<out.damage.count;++i)if(out.damage.types[i].id==id){
                found=true;
                if(!std::isfinite(out.damage.types[i].base)||out.damage.types[i].base!=0)return true;
            }

            return !found;
        };
        auto resistanceError=[&](Code value){
            if(value==Code::Ready||out.resistanceCode!=Code::Ready)return;
            out.resistanceCode=value==Code::Read?Code::Read:(value==Code::Penetration?Code::Penetration:Code::Resistance);
        };
        for(unsigned i=0;i<out.count;++i){
            auto& type=out.types[i];
            try {
                const bool required=requiresResistance(type.id);
                type.resistance.applicable=required;
                if(!required){
                    type.resistance.kind=ResistanceKind::Percentage;
                    type.resistance.state=DamageInputState::Ready;type.resistance.code=Code::Ready;
                    type.resistance.beforeEp37=type.resistance.afterEp37=0;type.resistance.sourceScale=1;
                    type.channel.resistance={0};type.channel.mode=ArmorMode::Percentage;
                    if(auto* trace=traceFor(out,type.id))resistanceStep(*trace,ResistanceStage::Applicability,ResistanceObservation::NotApplicable,Code::Ready,0,"all known pre-armor contributions are zero");
                    type.channel.contributesToHealth=true;++out.resistanceNotRequired;
                    continue;
                }
                if(auto* trace=traceFor(out,type.id))resistanceStep(*trace,ResistanceStage::Applicability,ResistanceObservation::Ready,Code::Ready,1,"positive or unknown contribution requires resistance");
                const A avif=r.get<A>(types[i]+0x38);
                if(!avif){
                    type.resistanceBypass=true;type.resistance.kind=ResistanceKind::Bypass;
                    type.resistance.state=DamageInputState::Ready;type.resistance.code=Code::Ready;
                    type.resistance.beforeEp37=type.resistance.afterEp37=0;type.resistance.sourceScale=1;
                    type.channel.resistance={0};type.channel.mode=ArmorMode::Percentage;
                    if(auto* trace=traceFor(out,type.id))resistanceStep(*trace,ResistanceStage::TypeResistanceAv,ResistanceObservation::NotApplicable,Code::Ready,0,"type +38 is null; native resistance/armor/EP94 bypass");
                    type.channel.contributesToHealth=true;++out.resistanceBypassed;
                    continue;
                }
                const auto probe=q.resistance(avif,ep37,ep37Ready,&out.ep37);
                type.resistance={avif,probe.kind,
                    probe.code==Code::Ready?DamageInputState::Ready:DamageInputState::Unknown,
                    probe.code,true,probe.gate,probe.before,probe.after,probe.scale,
                    probe.normalizedBlend,probe.normalizedSourceLevel,probe.normalizedTargetLevel,
                    probe.normalizedLevel,probe.normalizedMinimum,probe.normalizedMaximum,
                    probe.mode,probe.parameters,probe.power,probe.ep37Applied};
                if(auto* trace=traceFor(out,type.id))*trace=probe.trace;
                type.resistanceBypass=probe.bypass;
                type.channel.resistance={probe.after};
                type.channel.mode=probe.mode;type.channel.parameters=probe.parameters;
                type.channel.contributesToHealth=probe.kind!=ResistanceKind::RadiationExposure;
                if(probe.code==Code::Ready)++out.resistanceReady;else resistanceError(probe.code);
            }catch(const Failure& f){
                if(fatal(f))throw;
                const auto issue=f.code==Code::Read?Code::Read:Code::Resistance;
                type.resistance.state=DamageInputState::Unknown;type.resistance.code=issue;
                type.resistance.beforeEp37=type.resistance.afterEp37=missing;
                if(auto* trace=traceFor(out,type.id)){*trace={};resistanceFailure(*trace,ResistanceStage::TypeResistanceAv,f);}
                resistanceError(issue);
            }
        }
        updateResistancePrimary(out);

        q.objects={target,player,w.weapon,0};q.kinds={0,0,1,2};q.contextCount=4;q.effectOwner=target;
        for(unsigned i=0;i<out.count;++i){
            auto& type=out.types[i];q.objects[3]=types[i];
            auto* typeTrace=traceFor(out,type.id);
            auto* ep94Diagnostic=typeTrace?&typeTrace->ep94:nullptr;
            if(ep94Diagnostic)ep94Diagnostic->typeId=type.id;
            if(!type.resistance.applicable){
                type.code=Code::Ready;
                type.channel.incomingMultiplier=out.multiplier.value;
                type.channel.typeMultiplier=1;
                continue;
            }
            Value v{};
            try {

                if(!type.resistanceBypass){
                    const A resistance=r.get<A>(types[i]+0x38);need(ptr(resistance),Code::DamageType);q.form(resistance,Rva::r7c537a9648c5,0x78);
                    v=evaluate(94,"Mod Typed Incoming Weapon Damage",Code::Ep94,ep94Diagnostic,true,target);
                }else v={1.0f,Code::Ready};
            }catch(const Failure& f){if(fatal(f))throw;v={missing,f.code==Code::Read?Code::Read:Code::DamageType};}

            type.code=v.code;type.channel.incomingMultiplier=type.resistanceBypass?1.0f:out.multiplier.value;type.channel.typeMultiplier=v.value;
            if(out.typesCode==Code::Ready&&v.code!=Code::Ready)out.typesCode=v.code;
        }
        r.verify();const auto again=DamageRetention::equipped(r,base,player);
        need(again.status==DamageRetention::Status::Ready&&again.weapon==w.weapon&&again.instance==w.instance&&again.item==w.item,Code::Changed);
        out.ep36.verified=true;
    }catch(const Failure& f){invalidate(out,f.code);}catch(...){invalidate(out,Code::Read);}
    out.reads=telemetry.reads;out.bytes=telemetry.bytes;out.diagnostics=telemetry.diagnostics;return out;
}

bool rangeIdentityReady(const DamageRetention::Snapshot& range,const Incoming& incoming) noexcept {
    if(range.status!=DamageRetention::Status::Ready||!range.weaponId||!incoming.damage.weaponId)return false;
    return range.weaponId==incoming.damage.weaponId&&range.instance==incoming.damage.instance;
}

void invalidateDamage(Snapshot& out,Code error) noexcept {
    out.fullDamage={};
    out.fullDamage.status=CombatMath::PredictionStatus::Unknown;
    out.fullDamage.blocker=error;
    out.fullDamage.partial=true;
    if(static_cast<unsigned>(error)<64)out.fullDamage.blockers=1ull<<static_cast<unsigned>(error);
}

void finalizeDamage(Snapshot& out,float rangeRetention,unsigned projectiles,bool rangeReady,Code rangeCode) noexcept {
    out.fullDamage={};
    ResistanceLogScope resistanceLog{out};
    auto& full=out.fullDamage;full.rangeRetention=rangeRetention;full.projectiles=projectiles;
    auto block=[&](Code value){
        if(value==Code::Ready||static_cast<unsigned>(value)>=64)return;
        full.blockers|=1ull<<static_cast<unsigned>(value);
        if(full.blocker==Code::Starting)full.blocker=value;
    };
    auto typeFor=[&](unsigned id)->const IncomingType*{
        for(unsigned i=0;i<out.incoming.count;++i)if(out.incoming.types[i].id==id)return &out.incoming.types[i];
        return nullptr;
    };
    try {
        if(out.incoming.ep36.confirmedImmunity||out.incoming.ep36.unresolvedImmunity){
            block(out.incoming.multiplier.code==Code::Ready?Code::Ep36:out.incoming.multiplier.code);
            return;
        }
        bool estimated=false,useEstimate=false;float additive=missing,multiplicative=missing;
        if(out.additive.code==Code::Ready&&out.multiplicative.code==Code::Ready){
            additive=out.additive.value;multiplicative=out.multiplicative.value;
        }else if(out.estimate.additive.code==Code::Ready&&out.estimate.multiplicative.code==Code::Ready){
            additive=out.estimate.additive.value;multiplicative=out.estimate.multiplicative.value;
            estimated=true;useEstimate=true;
        }else{

            const auto failedCode=[](Code value){return value!=Code::Ready&&value!=Code::Starting&&value!=Code::Disabled;};
            const bool estimateFailed=failedCode(out.estimate.additive.code)||failedCode(out.estimate.multiplicative.code);
            if(estimateFailed){
                block(out.estimate.additive.code);block(out.estimate.multiplicative.code);
                block(out.additive.code);block(out.multiplicative.code);
            }else{
                block(out.additive.code);block(out.multiplicative.code);
                block(out.estimate.additive.code);block(out.estimate.multiplicative.code);
            }
            block(Code::FinalDamage);return;
        }
        const unsigned weaponId=useEstimate?out.estimate.weaponId:out.weaponId;
        const unsigned targetId=useEstimate?out.estimate.targetId:out.targetId;
        if(!weaponId||!out.incoming.damage.weaponId||weaponId!=out.incoming.damage.weaponId){block(Code::Changed);return;}
        if(useEstimate&&out.estimate.targetId&&out.estimate.targetId!=out.targetId){block(Code::Changed);return;}
        if(targetId&&out.incoming.targetId&&targetId!=out.incoming.targetId){block(Code::Changed);return;}
        if(useEstimate&&out.estimate.instance&&out.incoming.damage.instance&&out.estimate.instance!=out.incoming.damage.instance){block(Code::Changed);return;}
        if(out.weakpoint.weaponId&&out.weakpoint.weaponId!=weaponId){block(Code::Changed);return;}
        if(out.weakpoint.instance&&out.incoming.damage.instance&&out.weakpoint.instance!=out.incoming.damage.instance){block(Code::Changed);return;}
        if(out.weakpoint.targetId&&out.weakpoint.targetId!=out.targetId){block(Code::Changed);return;}
        if(out.weakpoint.multiplier.code!=Code::Ready||!std::isfinite(out.weakpoint.multiplier.value)||out.weakpoint.multiplier.value<0){
            block(out.weakpoint.multiplier.code);block(Code::FinalDamage);return;
        }
        const float w=out.weakpoint.multiplier.value;
        full.estimatedSelectedPart=out.weakpoint.part!=0xFFFFFFFF;
        full.estimatedCurrentEquipped=out.incoming.damage.currentEquippedEstimate;
        const auto& damage=out.incoming.damage;
        if(damage.state!=DamageInputState::Estimate&&damage.state!=DamageInputState::Ready){
            if(damage.gateCode!=Code::Ready)block(damage.gateCode);
            else if(!damage.count)block(Code::DamageType);
        }
        std::array<CombatMath::DamageBucketSpec,69> specs{};
        unsigned count=0;
        auto add=[&](unsigned typeId,float base,float q,const IncomingType& type,Code baseCode,Code qCode){
            if(!std::isfinite(base)||base<0){block(baseCode);return;}

            if(base==0)return;
            if(!std::isfinite(q)){block(qCode);return;}
            if(count>=specs.size()){block(Code::FinalDamage);return;}
            auto& spec=specs[count++];spec={};
            spec.typeId=typeId;spec.base=base;spec.damageTypeActorValue=q;spec.bodyPartMultiplier=w;
            spec.contributesToHealth=type.channel.contributesToHealth;
            spec.mergeGroup=type.resistance.kind==ResistanceKind::Physical?CombatMath::DamageMergeGroup::Physical:CombatMath::DamageMergeGroup::Independent;
            spec.armorBypass=type.resistanceBypass;
            spec.resistanceAfterEp37=type.resistance.afterEp37;
            spec.mode=type.channel.mode;spec.parameters=type.channel.parameters;
            spec.incomingMultiplier=type.resistanceBypass?1.0f:
                (out.incoming.multiplier.code==Code::Ready?out.incoming.multiplier.value:CombatMath::unknown);
            spec.typeMultiplier=type.code==Code::Ready?type.channel.typeMultiplier:CombatMath::unknown;
            spec.immunity=CombatMath::ImmunityState::NotModeled;
            spec.estimated=estimated||damage.currentEquippedEstimate||full.estimatedSelectedPart;
            if(type.resistance.state!=DamageInputState::Ready&&!type.resistanceBypass)block(type.resistance.code);
            if(out.incoming.multiplier.code!=Code::Ready&&!type.resistanceBypass)block(Code::Ep36);
            if(type.code!=Code::Ready&&!type.resistanceBypass)block(type.code);
        };
        const auto* defaultType=typeFor(damage.defaultTypeId);
        if(!defaultType){block(Code::DamageType);}
        else{
            if(damage.defaultBase.state==DamageInputState::Ready&&
               std::isfinite(damage.defaultBase.value)&&damage.defaultBase.value==0){}
            else if(damage.defaultBase.state==DamageInputState::Ready&&damage.defaultQ.state==DamageInputState::Ready)
                add(damage.defaultTypeId,damage.defaultBase.value,damage.defaultQ.value,*defaultType,damage.defaultBase.code,damage.defaultQ.code);
            else{
                block(damage.defaultBase.state==DamageInputState::Ready?damage.defaultQ.code:damage.defaultBase.code);
            }
        }
        for(unsigned i=0;i<damage.count;++i){
            const auto& type=damage.types[i];const auto* incomingType=typeFor(type.id);
            if(!incomingType){block(Code::DamageType);continue;}
            if(!std::isfinite(type.base)){block(type.baseCode);continue;}
            if(type.base==0)continue;
            if(type.baseCode!=Code::Ready&&type.state!=DamageInputState::Ready)block(type.baseCode);
            if(type.state!=DamageInputState::Ready||!std::isfinite(type.q.value)){
                block(type.q.state==DamageInputState::Unknown?type.q.code:type.baseCode);continue;
            }
            if(type.id==damage.defaultTypeId&&damage.defaultQ.state==DamageInputState::Ready&&
               std::isfinite(type.q.value)&&std::fabs(type.q.value-damage.defaultQ.value)>0.000001f){
                block(Code::DamageType);continue;
            }
            add(type.id,type.base,type.q.value,*incomingType,type.baseCode,type.q.code);
        }
        if(!rangeReady||!std::isfinite(rangeRetention)||rangeRetention<0)block(rangeCode==Code::Ready?Code::Range:rangeCode);
        if(!projectiles)block(Code::Projectile);
        if(!count){block(Code::FinalDamage);return;}
        CombatMath::DamageChainInput input{};
        input.buckets=specs.data();input.count=count;input.additive=additive;input.multiplicative=multiplicative;
        input.rangeReady=rangeReady&&projectiles>0;input.rangeRetention=rangeRetention;input.projectiles=projectiles;
        const auto result=CombatMath::predictDamageChain(input);
        full.beforeArmor=result.beforeArmor;full.afterArmor=result.afterArmor;
        full.postIncoming=result.postIncoming;full.perProjectile=result.perProjectile;
        full.allProjectiles=result.allProjectiles;full.armorRetention=result.armorRetention;
        full.beforeArmorReady=result.beforeArmorReady;full.afterArmorReady=result.afterArmorReady;
        full.postIncomingReady=result.postIncomingReady;full.projectileReady=result.projectileReady;
        full.containsNonHealth=result.containsNonHealth;
        full.estimatedImmunity=result.immunityNotModeled;
        full.estimated=result.estimated||estimated||damage.currentEquippedEstimate||full.estimatedSelectedPart;
        full.count=static_cast<unsigned>(std::min<std::size_t>(result.bucketCount,full.buckets.size()));
        for(unsigned i=0;i<full.count;++i){
            const auto& source=result.buckets[i];auto& target=full.buckets[i];
            target.typeId=source.typeId;target.damage=source.damage;
            target.afterArmor=source.afterArmor;target.postIncoming=source.postIncoming;
            target.perProjectile=source.perProjectile;target.armorRetention=source.armorRetention;
            target.physicalMerged=source.physicalMerged;target.bypassedArmor=source.bypassedArmor;
            const auto* type=typeFor(source.typeId);
            if(type){
                target.resistanceBeforeEp37=type->resistance.beforeEp37;
                target.resistanceAfterEp37=type->resistance.afterEp37;
                target.nonHealth=!type->channel.contributesToHealth;
            }
            target.code=Code::Ready;
            if(!source.damageReady)target.code=type?type->resistance.code:Code::FinalDamage;
            else if(!source.armorReady)target.code=type?type->resistance.code:Code::Resistance;
            else if(!source.postIncomingReady)target.code=type&&type->code!=Code::Ready?type->code:Code::Ep36;
            if(target.code!=Code::Ready)block(target.code);
        }
        full.physicalMerged=std::any_of(full.buckets.begin(),full.buckets.begin()+full.count,[](const FullDamageBucket& v){return v.physicalMerged;});
        if(full.blockers){
            full.projectileReady=false;full.perProjectile=full.allProjectiles=CombatMath::unknown;
            full.status=CombatMath::PredictionStatus::Unknown;
        }else if(result.projectileReady){
            full.status=full.estimated?CombatMath::PredictionStatus::Estimate:CombatMath::PredictionStatus::Ready;
            full.blocker=Code::Ready;
        }else{
            full.status=CombatMath::PredictionStatus::Unknown;
            if(result.error!=CombatMath::Error::None)block(Code::FinalDamage);
        }
        full.partial=full.blockers!=0;
    }catch(const Failure& f){invalidateDamage(out,f.code);}
    catch(...){invalidateDamage(out,Code::Read);}
}

Snapshot sample(const ReadOnly::Reader& source,A base,A player,A target,unsigned targetId) noexcept {
    Snapshot out{};out.targetId=targetId;
    if(!player){invalidate(out,Code::NoPlayer);return out;}
    if(!target||!targetId){invalidate(out,Code::NoTarget);return out;}
    try {
        need(ReadOnly::range(base,imageSize)&&ptr(player)&&ptr(target),Code::Read);Reads r{source,out,"strict"};
        const auto ph=r.block<0x28>(player),th=r.block<0x28>(target);
        need(at<A>(ph.data(),0)==base+Rva::rf3d2bc2b77ef&&ph[0x26]==0xB9,Code::NoPlayer);
        need(th[0x26]==0x55&&at<unsigned>(th.data(),0x20)==targetId&&at<A>(th.data(),0)>=base&&at<A>(th.data(),0)<base+imageSize,Code::NoTarget);
        const auto weapon=DamageRetention::equipped(r,base,player);need(weapon.status==DamageRetention::Status::Ready,weapon.status==DamageRetention::Status::Changed?Code::Changed:Code::Weapon);out.weaponId=weapon.id;
        Query q{r,base,player,target,weapon.weapon,weapon.instance,{}};
        const int family=r.get<signed char>(weapon.weapon+0x3C3);
        out.breakdown.weaponDiscriminator=family;
        need(family==9,Code::UnsupportedWeapon);
        Code aError=Code::Ready,mError=Code::Ready;
        auto term=[&](Code& error,Code fail,const auto& fn){try {const float v=fn();need(std::isfinite(v),fail);return v;}catch(const Failure& f){if(fatal(f))throw;if(error==Code::Ready)error=f.code==Code::Read?Code::Read:fail;return missing;}};
        CombatMath::AttackPrefix prefix{};prefix.path=CombatMath::WeaponBonusPath::Standard;prefix.explosionFactor=1;
        const float melee=term(aError,Code::Seed,[&]{return q.slot(player,Rva::rad110748a9b8);});
        Truth additiveMelee=Truth::Unknown;
        try {additiveMelee=q.setting(Rva::re3e8aeed3f4b,"bCombatUseAdditiveMeleeAttackBonus",true)?Truth::Accepted:Truth::Rejected;}catch(const Failure& f){if(fatal(f))throw;}
        prefix.seed=CombatMath::stage3Seeds(family,melee,Truth::Unknown,additiveMelee);
        if(!std::isfinite(prefix.seed.additive)&&aError==Code::Ready)aError=Code::Seed;
        if(!std::isfinite(prefix.seed.multiplicative))mError=Code::Seed;
        Value sourceScale{missing,Code::SourceScale};Truth sourceScaleCondition=Truth::Unknown;int sourceScaleSelector=-1;
        try{
            const auto scale=q.sourceScale();prefix.sourceScale=scale.value;sourceScale={scale.value,Code::Ready};
            sourceScaleCondition=scale.condition;sourceScaleSelector=scale.selector;
        }catch(const Failure& f){
            if(fatal(f))throw;prefix.sourceScale=missing;
            sourceScale.code=f.code==Code::Read?Code::Read:Code::SourceScale;
            if(mError==Code::Ready)mError=f.code==Code::Read?Code::Read:Code::SourceScale;
        }
        prefix.ep35=term(mError,Code::Ep35,[&]{const auto e=q.effects(35,"Mod Weapon Attack Damage");const auto v=CombatMath::predictEntryPoint(1,e.rows.data(),e.count,true);need(static_cast<bool>(v),Code::Ep35);return v.value;});
        prefix.weaponIndexFactor=term(mError,Code::WeaponFactor,[&]{if(!(q.weaponFlags()&0x40000000)||!r.get<A>(weapon.weapon+0x450))return 1.0f;throw Failure{Code::WeaponFactor};});
        prefix.weaponEffectFactor=term(mError,Code::WeaponFactor,[&]{const auto enabled=r.get<unsigned char>(base+Rva::re82582a20b61);need(enabled<=1,Code::WeaponFactor);if(!enabled||!r.get<A>(weapon.weapon+0x458))return 1.0f;throw Failure{Code::WeaponFactor};});
        Query::Effects ep167{};bool complete=false;

        if(std::isfinite(prefix.seed.additive)){
        const A firing=r.get<A>(weapon.instance+0xC0);
        prefix.firingFactor=term(aError,Code::Weapon,[&]{return firing?r.get<float>(firing+0x2C):1.0f;});
        prefix.apBonus=term(aError,Code::Ap,[&]{return q.apBonus();});
        prefix.powerBonus=0;
        prefix.proximityBonus=term(aError,Code::TargetState,[&]{return q.proximityBonus();});
        prefix.receivedBonus=term(aError,Code::TargetState,[&]{return q.slot(target,Rva::re0775f9f3508)*0.01f;});
        prefix.stateBonus=term(aError,Code::TargetState,[&]{return targetState(q);});
        prefix.partBonus=term(aError,Code::Part,[&]{need(q.slot(player,Rva::rd84ded806168)==0,Code::Part);const auto e=q.effects(200,"Mod Attack Damage On Striking Appendage");need(e.count==0,Code::Part);return 0.0f;});
        prefix.consecutiveBonus=term(aError,Code::Context,[&]{const auto count=r.get<unsigned char>(player+0xAAC);if(!count)return 0.0f;const auto e=q.effects(189,"Mod Damage on Consecutive Hits");const auto v=CombatMath::predictEntryPoint(0,e.rows.data(),e.count,true);need(static_cast<bool>(v),Code::Context);return count*v.value;});

        prefix.contextPresent=Truth::Rejected;prefix.contextFactor=1;
        if(aError==Code::Ready){try{ep167=q.effects(167,"Mod Weapon Dmg Bonus Mult");complete=true;}catch(const Failure& f){if(fatal(f))throw;aError=Code::Ep167;}}
        }
        auto result=CombatMath::attackPrefix(prefix,ep167.rows.data(),ep167.count,complete);r.epMath(result);
        if(!result.additive&&aError==Code::Ready)aError=Code::Ep167;
        CombatMath::AttackSuffix suffix{};suffix.sneakFactor=1;suffix.critical=Truth::Rejected;
        suffix.pvpFactor=1;suffix.shotCountFactor=1;suffix.contextPresent=Truth::Rejected;
        suffix.attackDamageMult=term(mError,Code::Av,[&]{return q.slot(player,Rva::ra44c3ca31b34);});
        suffix.fsourceFactor=term(mError,Code::SourceFactor,[&]{const A vt=r.get<A>(player+0x50);need(q.image(vt)&&r.get<A>(vt+0x70)==base+Rva::rb6972c60c98d,Code::SourceFactor);if(r.get<unsigned char>(base+Rva::rce13a78f4674))need(!r.get<A>(base+Rva::r5d6ad1a9e729),Code::SourceFactor);return r.get<float>(base+Rva::rf6ea62ff3572);});
        suffix.targetFactor=term(mError,Code::TargetFactor,[&]{if(!(r.get<unsigned>(target+0x874)&0x4000))return 1.0f;throw Failure{Code::TargetFactor};});
        result=CombatMath::attackSuffix(result,suffix);
        out.breakdown=breakdown(prefix,suffix,result,family);
        out.additive={result.additive.value,result.additive?Code::Ready:(aError==Code::Ready?Code::Invalid:aError)};
        out.multiplicative={result.multiplicative.value,result.multiplicative?Code::Ready:(mError==Code::Ready?Code::Invalid:mError)};
        out.mSeed={result.multiplicativeSeed.value,result.multiplicativeSeed?Code::Ready:(mError==Code::Ready?Code::Invalid:mError)};
        out.sourceScale=sourceScale;out.sourceScaleCondition=sourceScaleCondition;out.sourceScaleSelector=sourceScaleSelector;
        r.verify();const auto again=DamageRetention::equipped(r,base,player);need(again.status==DamageRetention::Status::Ready&&again.weapon==weapon.weapon&&again.instance==weapon.instance&&again.item==weapon.item&&again.id==weapon.id,Code::Changed);
    }catch(const Failure& f){invalidate(out,f.code);}catch(...){invalidate(out,Code::Read);}
    return out;
}

Estimate estimate(const ReadOnly::Reader& source,A base,A player,A target,unsigned targetId,const EstimateContext& c) noexcept {
    Estimate out{};out.targetId=targetId;for(unsigned i=0;i<categoryIds.size();++i)out.categories[i].id=categoryIds[i];
    Snapshot telemetry{};telemetry.targetId=targetId;
    if(!player||!target||!targetId){
        const auto error=!player?Code::NoPlayer:Code::NoTarget;
        out.additive.code=out.multiplicative.code=error;
        out.mSeed={missing,error};out.sourceScale={missing,error};
        note(out,error);return out;
    }
    try {
        need(c.ordinaryRanged&&c.direct&&!c.explosive&&!c.bash,Code::Context);
        need(ReadOnly::range(base,imageSize)&&ptr(player)&&ptr(target),Code::Read);Reads r{source,telemetry,"estimate"};
        const auto ph=r.block<0x28>(player),th=r.block<0x28>(target);
        need(at<A>(ph.data(),0)==base+Rva::rf3d2bc2b77ef&&ph[0x26]==0xB9,Code::NoPlayer);
        need(th[0x26]==0x55&&at<unsigned>(th.data(),0x20)==targetId,Code::NoTarget);
        const auto w=DamageRetention::equipped(r,base,player);need(w.status==DamageRetention::Status::Ready,w.status==DamageRetention::Status::Changed?Code::Changed:Code::Weapon);
        telemetry.weaponId=w.id;out.weapon=w.weapon;out.instance=w.instance;out.weaponId=w.id;
        Query q{r,base,player,target,w.weapon,w.instance,{}};

        const int family=r.get<signed char>(w.weapon+0x3C3);out.breakdown.weaponDiscriminator=family;
        need(family==9,Code::UnsupportedWeapon);
        out.assumptions|=H01;out.knownPrefix=1;out.knownTerms=1;
        CombatMath::AttackPrefix p{};p.seed={1,1};p.path=CombatMath::WeaponBonusPath::Standard;p.explosionFactor=1;
        p.powerBonus=0;p.contextPresent=Truth::Rejected;p.contextFactor=1;
        Code aError=Code::Ready,mError=Code::Ready;
        auto term=[&](Code& error,Code fallback,const auto& fn){try{const float x=fn();need(std::isfinite(x),fallback);return x;}catch(const Failure& f){if(fatal(f))throw;const auto issue=f.code==Code::Read?Code::Read:fallback;note(out,issue);if(f.code==Code::Av)note(out,Code::Av);if(error==Code::Ready)error=issue;return missing;}};
        auto addKnown=[&](float v){if(std::isfinite(v)){out.knownPrefix+=v;++out.knownTerms;}};
        Value sourceScale{missing,Code::SourceScale};Truth sourceScaleCondition=Truth::Unknown;int sourceScaleSelector=-1;
        try{
            const auto scale=q.sourceScale();p.sourceScale=scale.value;sourceScale={scale.value,Code::Ready};
            sourceScaleCondition=scale.condition;sourceScaleSelector=scale.selector;
        }catch(const Failure& f){
            if(fatal(f))throw;p.sourceScale=missing;
            const auto issue=f.code==Code::Read?Code::Read:Code::SourceScale;
            sourceScale.code=issue;note(out,issue);
            if(mError==Code::Ready)mError=issue;
        }
        p.ep35=term(mError,Code::Ep35,[&]{const auto e=q.effects(35,"Mod Weapon Attack Damage");const auto v=CombatMath::predictEntryPoint(1,e.rows.data(),e.count,true);need(static_cast<bool>(v),Code::Ep35);return v.value;});
        p.weaponIndexFactor=term(mError,Code::WeaponFactor,[&]{if(!(q.weaponFlags()&0x40000000)||!r.get<A>(w.weapon+0x450))return 1.0f;throw Failure{Code::WeaponFactor};});
        p.weaponEffectFactor=term(mError,Code::WeaponFactor,[&]{const auto flag=r.get<unsigned char>(base+Rva::re82582a20b61);need(flag<=1,Code::WeaponFactor);if(!flag||!r.get<A>(w.weapon+0x458))return 1.0f;throw Failure{Code::WeaponFactor};});
        unsigned projectiles=0;
        p.firingFactor=term(aError,Code::Weapon,[&]{

            const A ammo=r.get<A>(w.instance+0x88);q.form(ammo,Rva::r272fea17b27c,0x3C);
            const A firing=r.get<A>(w.instance+0xC0);need(ptr(firing),Code::Weapon);
            projectiles=r.get<unsigned char>(firing+0x38);need(projectiles>0,Code::Weapon);
            return r.get<float>(firing+0x2C);
        });addKnown(p.firingFactor-1);
        p.apBonus=term(aError,Code::Ap,[&]{return q.apBonus();});addKnown(p.apBonus);
        p.proximityBonus=term(aError,Code::TargetState,[&]{return q.proximityBonus();});addKnown(p.proximityBonus);
        p.receivedBonus=term(aError,Code::TargetState,[&]{return q.slot(target,Rva::re0775f9f3508)*0.01f;});addKnown(p.receivedBonus);
        p.stateBonus=term(aError,Code::TargetState,[&]{return targetState(q);});addKnown(p.stateBonus);

        p.partBonus=term(aError,Code::Part,[&]{
            const float av=q.slot(player,Rva::rd84ded806168);const auto e=q.effects(200,"Mod Attack Damage On Striking Appendage");
            if(av==0&&e.count==0)return 0.0f;
            need(c.vats!=0,Code::Part);const unsigned part=selectedPart(q,c);out.part=part;
            if(part==0){out.assumptions|=H05;return av*0.01f;}
            if((part>=6&&part<=16)||part==23||part==24){const auto value=CombatMath::predictEntryPoint(0,e.rows.data(),e.count,true);need(static_cast<bool>(value),Code::Part);out.assumptions|=H05;return value.value;}
            return 0.0f;
        });addKnown(p.partBonus);
        p.consecutiveBonus=term(aError,Code::Context,[&]{const auto count=r.get<unsigned char>(player+0xAAC);if(!count)return 0.0f;const auto e=q.effects(189,"Mod Damage on Consecutive Hits");const auto v=CombatMath::predictEntryPoint(0,e.rows.data(),e.count,true);need(static_cast<bool>(v),Code::Context);return count*v.value;});addKnown(p.consecutiveBonus);
        if(c.observedEvent){
            p.contextPresent=c.attackContextPresent;p.contextFactor=c.attackContextFactor;
            if(p.contextPresent!=Truth::Rejected){
                const float mode=term(aError,Code::Context,[&]{return q.setting(Rva::r810e9af21999,"bCombatUseAdditiveVATSAttackBonus",true);});
                p.additiveContext=std::isfinite(mode)?(mode!=0?Truth::Accepted:Truth::Rejected):Truth::Unknown;
                if(p.contextPresent==Truth::Unknown||!std::isfinite(p.contextFactor)||p.additiveContext==Truth::Unknown){note(out,Code::Context);if(aError==Code::Ready)aError=Code::Context;if(mError==Code::Ready)mError=Code::Context;}
                else if(p.additiveContext==Truth::Accepted)addKnown(p.contextFactor-1);
            }
        }
        Query::Effects ep{};bool complete=false;

        try{ep=q.effects(167,"Mod Weapon Dmg Bonus Mult",&out);complete=true;}catch(const Failure& f){if(fatal(f))throw;note(out,Code::Ep167);if(aError==Code::Ready)aError=Code::Ep167;}
        if(complete){
            bool additiveOnly=true;float sum=0;
            for(unsigned i=0;i<ep.count;++i){const auto& e=ep.rows[i];
                if(e.condition==CombatMath::Condition::Rejected||CombatMath::identityEffect(e))continue;
                if(e.operation!=CombatMath::EntryOperation::Add&&e.operation!=CombatMath::EntryOperation::AddActorValue){additiveOnly=false;continue;}
                if(e.condition==CombatMath::Condition::Matched&&std::isfinite(e.evaluatedValue)){
                    const float delta=e.operation==CombatMath::EntryOperation::Add?e.evaluatedValue:e.actorValue*e.evaluatedValue;if(std::isfinite(delta))sum+=delta;
                }
            }
            if(additiveOnly&&std::isfinite(sum))out.knownEpAddition=sum;

            if(!CombatMath::predictEntryPoint(1,ep.rows.data(),ep.count,true)){note(out,Code::Ep167);if(aError==Code::Ready)aError=Code::Ep167;}
        }
        auto result=CombatMath::attackPrefix(p,ep.rows.data(),ep.count,complete);r.epMath(result);
        CombatMath::AttackSuffix s{};s.sneakFactor=1;s.critical=Truth::Rejected;s.pvpFactor=1;s.shotCountFactor=1;
        s.contextPresent=p.contextPresent;s.contextFactor=p.contextFactor;s.additiveContext=p.additiveContext;
        s.additiveStealth=Truth::Accepted;
        if(c.observedEvent){
            if(c.sneak!=Truth::Rejected){out.assumptions|=H02;s.sneakFactor=c.sneak==Truth::Accepted?c.sneakFactor:missing;if(!std::isfinite(s.sneakFactor)){note(out,Code::Context);if(aError==Code::Ready)aError=Code::Context;}}
            if(c.critical!=Truth::Rejected){out.assumptions|=H03;s.critical=c.critical;s.criticalFactor=c.criticalFactor;
                s.criticalAmplitude=term(aError,Code::Context,[&]{return telemetry.diagnostics.criticalAmplitude=r.get<float>(player+0xA9C);});
                if(c.critical!=Truth::Accepted||!std::isfinite(c.criticalFactor)){note(out,Code::Context);if(aError==Code::Ready)aError=Code::Context;}}
        }
        s.attackDamageMult=term(mError,Code::Av,[&]{return q.slot(player,Rva::ra44c3ca31b34);});
        s.fsourceFactor=term(mError,Code::SourceFactor,[&]{const A vt=r.get<A>(player+0x50);need(q.image(vt)&&r.get<A>(vt+0x70)==base+Rva::rb6972c60c98d,Code::SourceFactor);if(r.get<unsigned char>(base+Rva::rce13a78f4674))need(!r.get<A>(base+Rva::r5d6ad1a9e729),Code::SourceFactor);return r.get<float>(base+Rva::rf6ea62ff3572);});
        s.targetFactor=term(mError,Code::TargetFactor,[&]{if(!(r.get<unsigned>(target+0x874)&0x4000))return 1.0f;throw Failure{Code::TargetFactor};});
        result=CombatMath::attackSuffix(result,s);
        out.breakdown=breakdown(p,s,result,family);
        out.additive={result.additive.value,result.additive?Code::Ready:(aError==Code::Ready?Code::Ep167:aError)};
        out.multiplicative={result.multiplicative.value,result.multiplicative?Code::Ready:(mError==Code::Ready?Code::Invalid:mError)};
        out.mSeed={result.multiplicativeSeed.value,result.multiplicativeSeed?Code::Ready:(mError==Code::Ready?Code::Invalid:mError)};
        out.sourceScale=sourceScale;out.sourceScaleCondition=sourceScaleCondition;out.sourceScaleSelector=sourceScaleSelector;
        note(out,out.additive.code);note(out,out.multiplicative.code);
        r.verify();const auto again=DamageRetention::equipped(r,base,player);need(again.status==DamageRetention::Status::Ready&&again.weapon==w.weapon&&again.instance==w.instance&&again.item==w.item,Code::Changed);
    }catch(const Failure& f){out.additive={missing,f.code};out.multiplicative={missing,f.code};out.mSeed={missing,f.code};out.sourceScale={missing,f.code};out.sourceScaleCondition=Truth::Unknown;out.sourceScaleSelector=-1;note(out,f.code);out.knownPrefix=out.knownEpAddition=missing;}
    catch(...){out.additive={missing,Code::Read};out.multiplicative={missing,Code::Read};out.mSeed={missing,Code::Read};out.sourceScale={missing,Code::Read};out.sourceScaleCondition=Truth::Unknown;out.sourceScaleSelector=-1;note(out,Code::Read);out.knownPrefix=out.knownEpAddition=missing;}
    out.reads=telemetry.reads;out.bytes=telemetry.bytes;out.diagnostics=telemetry.diagnostics;return out;
}

}
