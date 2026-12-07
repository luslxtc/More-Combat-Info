#include "ui_model.h"
#include "product.h"
#include "diagnostics/diagnostics.h"
#include "../charge_time/attack_prediction.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>

namespace MoreCombatInfo {
namespace {
std::string number(float value,int precision) {
    if(!std::isfinite(value))return "--";
    if(value==0.0f)value=0.0f;
    char text[64]{};
    const auto res=std::to_chars(text,text+sizeof(text),value,std::chars_format::fixed,precision);
    if(res.ec!=std::errc())return "--";
    return std::string(text,static_cast<std::size_t>(res.ptr-text));
}
std::string multiplier(float value) { return number(value,3); }
float readyValue(const AttackPrediction::Value& value) {
    return value.code==AttackPrediction::Code::Ready?value.value:CombatMath::unknown;
}
bool invalidSnapshot(AttackPrediction::Code code) {
    using C=AttackPrediction::Code;
    return code==C::Read||code==C::Changed||code==C::Budget||code==C::Version;
}
std::string percentage(float value) {
    if(!std::isfinite(value))return "--";
    return number(value*100.0f,1)+"%";
}
std::string damage(float value) { return number(value,2); }
std::string resistance(float value) { return number(value,2); }
std::string distance(float value) { return number(value,1); }
std::string identifier(std::uint32_t value) {
    if(!value)return "--";
    char text[16]{};
    std::snprintf(text,sizeof(text),"%08X",value);
    return text;
}
std::string address(std::uint64_t value) {
    if(!value)return "--";
    char text[24]{};
    std::snprintf(text,sizeof(text),"%016llX",static_cast<unsigned long long>(value));
    return text;
}
std::string countValue(std::uint64_t value) {
    char text[32]{};
    const auto res=std::to_chars(text,text+sizeof(text),value);
    if(res.ec!=std::errc())return "0";
    return std::string(text,static_cast<std::size_t>(res.ptr-text));
}
std::string codeName(AttackPrediction::Code code) {
    return code==AttackPrediction::Code::Ready?std::string():std::string(AttackPrediction::code(code));
}
std::string errorDescription(const TextCatalog& text,AttackPrediction::Code code) {
    const auto name=codeName(code);
    return name.empty()?text.get("Status.ready"):text.get("Error."+name);
}
std::string modeBadge(const TextCatalog& text,AttackPrediction::Code code) {
    return code==AttackPrediction::Code::Ready?text.get("Status.ready"):codeName(code);
}
class Builder {
public:
    Builder(const TextCatalog& text):text_(text) {
        groups_.reserve(35);
    }
    Group& group(const char* id) {
        groups_.push_back({id,text_.get(std::string("Group.")+id),{}});
        return groups_.back();
    }
    void field(Group& group,const std::string& labelKey,const std::string& value,
               const std::string& badge={},const std::string& error={},bool muted=false) const {
        group.fields.push_back({text_.get(labelKey),value,badge,error,muted});
    }
    void rawField(Group& group,const std::string& label,const std::string& value,
                  const std::string& badge={},const std::string& error={},bool muted=false) const {
        group.fields.push_back({label,value,badge,error,muted});
    }
    std::string error(AttackPrediction::Code code) const {
        return codeName(code);
    }
    std::string badge(const char* key) const { return text_.get(key); }
    std::vector<Group> take() { return std::move(groups_); }
private:
    const TextCatalog& text_;
    std::vector<Group> groups_;
};

const AttackPrediction::ResistanceStep* resistanceStep(const AttackPrediction::ResistanceTrace& trace,
                                                       AttackPrediction::ResistanceStage stage) {
    for(unsigned i=0;i<trace.count&&i<trace.steps.size();++i)
        if(trace.steps[i].stage==stage)return &trace.steps[i];
    return nullptr;
}
const AttackPrediction::ResistanceTrace* resistanceTrace(const Distance::Snapshot& snapshot,
                                                        std::uint32_t typeId) {
    const auto& set=snapshot.attack.incoming.resistanceTrace;
    if(!set)return nullptr;
    for(unsigned i=0;i<set->count&&i<set->types.size();++i)
        if(set->types[i].typeId==typeId)return &set->types[i].trace;
    return nullptr;
}
std::string stepValue(const AttackPrediction::ResistanceTrace* trace,
                      AttackPrediction::ResistanceStage stage) {
    if(!trace)return "--";
    const auto* step=resistanceStep(*trace,stage);
    return step?resistance(step->value):"--";
}
std::string stepCode(const AttackPrediction::ResistanceTrace* trace,
                     AttackPrediction::ResistanceStage stage) {
    if(!trace)return "";
    const auto* step=resistanceStep(*trace,stage);
    return step?codeName(step->code):"";
}
struct Candidate {
    AttackPrediction::Value a{},m{};
    const AttackPrediction::AttackBreakdown* aBreakdown=nullptr;
    const AttackPrediction::AttackBreakdown* mBreakdown=nullptr;
    bool aEstimate=false,mEstimate=false;
};
Candidate candidate(const Distance::Snapshot& snapshot) {
    const auto& attack=snapshot.attack;
    const bool strictA=attack.additive.code==AttackPrediction::Code::Ready;
    const bool strictM=attack.multiplicative.code==AttackPrediction::Code::Ready;
    Candidate result{
        strictA?attack.additive:attack.estimate.additive,
        strictM?attack.multiplicative:attack.estimate.multiplicative,
        strictA?&attack.breakdown:&attack.estimate.breakdown,
        strictM?&attack.breakdown:&attack.estimate.breakdown,
        !strictA,!strictM
    };
    static const AttackPrediction::AttackBreakdown unavailable;
    if(invalidSnapshot(result.a.code))result.aBreakdown=&unavailable;
    if(invalidSnapshot(result.m.code))result.mBreakdown=&unavailable;
    return result;
}
std::string predictionBadge(const TextCatalog& text,
                            const Distance::Snapshot& snapshot) {
    const auto& full=snapshot.attack.fullDamage;
    if(full.status==CombatMath::PredictionStatus::Ready)return text.get("Status.ready");
    if(full.status==CombatMath::PredictionStatus::Estimate)return text.get("Status.estimate");
    return text.get("Status.unknown");
}
std::string finalError(const Distance::Snapshot& snapshot) {
    const auto& full=snapshot.attack.fullDamage;
    if(full.projectileReady)return {};
    return codeName(full.blocker);
}
void addErrors(Builder& builder,const Distance::Snapshot& snapshot,const TextCatalog& text) {
    auto& group=builder.group("Errors");
    const auto& attack=snapshot.attack;
    auto add=[&](const std::string& label,AttackPrediction::Code code) {
        if(code==AttackPrediction::Code::Ready)return;
        builder.field(group,label,errorDescription(text,code),modeBadge(text,code),codeName(code));
    };
    auto addTyped=[&](const std::string& label,std::uint32_t id,AttackPrediction::Code code) {
        if(code==AttackPrediction::Code::Ready)return;
        builder.rawField(group,std::string(label)+" "+identifier(id),
            errorDescription(text,code),modeBadge(text,code),codeName(code));
    };
    add("Error.final",attack.fullDamage.blocker);
    add("Error.additive_strict",attack.additive.code);
    add("Error.multiplicative_strict",attack.multiplicative.code);
    add("Error.additive_estimate",attack.estimate.additive.code);
    add("Error.multiplicative_estimate",attack.estimate.multiplicative.code);
    add("Error.mseed",attack.estimate.mSeed.code);
    add("Error.source_scale",attack.estimate.sourceScale.code);
    add("Error.body_part",attack.weakpoint.multiplier.code);
    add("Error.ep36",attack.incoming.multiplier.code);
    add("Error.ep94",attack.incoming.typesCode);
    add("Error.resistance",attack.incoming.resistanceCode);
    add("Error.damage_type",attack.incoming.damage.gateCode);
    for(unsigned i=0;i<attack.incoming.count;++i)
        addTyped(text.get("Error.ep94_type"),attack.incoming.types[i].id,
            attack.incoming.types[i].code);
    for(unsigned i=0;i<attack.incoming.damage.count;++i){
        addTyped(text.get("Error.base_type"),attack.incoming.damage.types[i].id,
            attack.incoming.damage.types[i].baseCode);
        addTyped(text.get("Error.q_type"),attack.incoming.damage.types[i].id,
            attack.incoming.damage.types[i].q.code);
    }
    if(snapshot.retention.status!=DamageRetention::Status::Ready)
        add("Error.range",AttackPrediction::Code::Range);
    if(!group.fields.size())
        builder.field(group,"Error.none",text.get("Status.none"),text.get("Status.pass"),{},true);

    const auto& primary=attack.incoming.resistancePrimaryReason;
    if(primary[0])builder.field(group,"Error.primary_reason",primary.data(),{},"RES01");
    if(attack.incoming.multiplier.code!=AttackPrediction::Code::Ready&&attack.incoming.ep36.count){
        const auto& row=attack.incoming.ep36.candidates[attack.incoming.ep36.count-1];
        char key[40]{};std::snprintf(key,sizeof(key),"%08X e%u: ",row.perk,row.effect);
        builder.field(group,"Error.ep36",std::string(key)+row.reason,{},"EP36");
    }
    auto diagnostics=[&](const char* label,const AttackPrediction::Diagnostics& diagnostics) {
        if(diagnostics.failureSection){
            std::string value=std::string(text.get("Field.failure_section"))+" "+
                diagnostics.failureSection;
            if(diagnostics.failureReason){
                value+=": ";
                value+=diagnostics.failureReason;
            }
            builder.field(group,label,value,{},"R01");
        }else if(diagnostics.failureReason){

            builder.field(group,label,std::string("Failure reason: ")+
                diagnostics.failureReason,{},"C01");
        }
        if(diagnostics.avFailure)
            builder.field(group,"Field.av_failure",diagnostics.avFailure,{},"AV01");
        if(diagnostics.targetFailure)
            builder.field(group,"Field.target_failure",diagnostics.targetFailure,{},"T02");
        if(diagnostics.guardFailureStage)
            builder.field(group,"Field.guard_failure",diagnostics.guardFailureStage,{},"R02");
    };
    diagnostics("Field.strict_failure",attack.diagnostics);
    diagnostics("Field.estimate_failure",attack.estimate.diagnostics);
    diagnostics("Field.incoming_failure",attack.incoming.diagnostics);
    const auto log=Diagnostics::status();
    builder.rawField(group,"Diagnostics log",std::string(Diagnostics::stateName(log.state))+" / "+countValue(log.bytes)+" bytes",
        {},log.error?"Win32 "+std::to_string(log.error):"");
}
}

DisplayMode parseDisplayMode(const std::string& value) noexcept {
    if(value=="Detailed"||value=="detailed")return DisplayMode::Detailed;
    if(value=="Diagnostic"||value=="diagnostic")return DisplayMode::Diagnostic;
    return DisplayMode::Simple;
}

const char* displayModeName(DisplayMode mode) noexcept {
    switch(mode){
    case DisplayMode::Simple:return "Simple";
    case DisplayMode::Detailed:return "Detailed";
    case DisplayMode::Diagnostic:return "Diagnostic";
    }
    return "Simple";
}

std::size_t visibleGroupCount(DisplayMode mode) noexcept {
    if(mode==DisplayMode::Simple)return 9;
    if(mode==DisplayMode::Detailed)return 20;
    return 35;
}

bool sampleIsLive(const Distance::Snapshot& snapshot,std::uint64_t now) noexcept {
    const auto sampledAt=snapshot.attack.sampledAt;
    return sampledAt!=0&&now>=sampledAt&&now-sampledAt<=liveSampleAgeLimitMs;
}

std::vector<Group> buildViewModel(const Distance::Snapshot& snapshot,const TextCatalog& text,
                                  DisplayMode mode,std::uint64_t now) {
    Builder builder(text);
    const bool dataStale=snapshot.attack.sampledAt!=0&&!sampleIsLive(snapshot,now);
    Distance::Snapshot staleView{};
    if(dataStale){
        staleView.sampledAt=snapshot.sampledAt;
        staleView.attack.sampledAt=snapshot.attack.sampledAt;
        staleView.attack.sampleStartedAt=snapshot.attack.sampleStartedAt;
        staleView.attack.sampleDurationMs=snapshot.attack.sampleDurationMs;
        staleView.attack.image=snapshot.attack.image;
    }
    const auto& view=dataStale?staleView:snapshot;
    const auto& attack=view.attack;
    const auto& baseInputs=attack.incoming.damage;
    const auto& full=attack.fullDamage;
    const auto chosen=candidate(view);

    auto& range=builder.group("RangeRetention");
    if(mode==DisplayMode::Simple){

        const float vatsDistance=view.locked.effectiveDistance*0.0468f;
        builder.field(range,"Field.vats_distance",
            view.vats==Distance::Status::Ready?distance(vatsDistance)+" Range units":"--",
            view.vats==Distance::Status::Ready?builder.badge("Status.measured"):Distance::reason(view.vats),{});
    }
    const bool rangeReady=view.retention.status==DamageRetention::Status::Ready&&std::isfinite(view.retention.value);
    builder.field(range,"Field.range_retention",rangeReady?percentage(view.retention.value):"--",
        rangeReady?builder.badge("Status.estimate"):builder.badge("Status.unknown"),
        rangeReady?"":DamageRetention::reason(view.retention.status));

    auto& bases=builder.group("BaseDamage");
    const bool defaultBaseKnown=baseInputs.defaultBase.code==AttackPrediction::Code::Ready&&
        baseInputs.defaultBase.state!=AttackPrediction::DamageInputState::Unknown&&
        std::isfinite(baseInputs.defaultBase.value);
    builder.field(bases,"Field.base_default",defaultBaseKnown?damage(baseInputs.defaultBase.value):"--",
        baseInputs.defaultBase.state==AttackPrediction::DamageInputState::Ready?builder.badge("Status.ready"):
            (baseInputs.defaultBase.state==AttackPrediction::DamageInputState::Estimate?builder.badge("Status.estimate"):builder.badge("Status.unknown")),
        defaultBaseKnown?"":builder.error(baseInputs.defaultBase.code));
    for(unsigned i=0;i<baseInputs.count;++i){
        const auto& type=baseInputs.types[i];

        const bool known=type.baseCode==AttackPrediction::Code::Ready&&std::isfinite(type.base);
        builder.rawField(bases,"B "+identifier(type.id),known?damage(type.base):"--",
            known?(type.state==AttackPrediction::DamageInputState::Estimate?builder.badge("Status.estimate"):builder.badge("Status.ready")):
                (type.state==AttackPrediction::DamageInputState::Estimate?builder.badge("Status.estimate"):builder.badge("Status.unknown")),
            known?"":builder.error(type.baseCode));
    }

    auto& additive=builder.group("Additive");
    builder.field(additive,"Field.a_candidate",multiplier(readyValue(chosen.a)),
        chosen.aEstimate?builder.badge("Status.estimate"):builder.badge("Status.ready"),
        chosen.a.code==AttackPrediction::Code::Ready?"":builder.error(chosen.a.code));

    auto& multiplicative=builder.group("Multiplicative");
    builder.field(multiplicative,"Field.m_candidate",multiplier(readyValue(chosen.m)),
        chosen.mEstimate?builder.badge("Status.estimate"):builder.badge("Status.ready"),
        chosen.m.code==AttackPrediction::Code::Ready?"":builder.error(chosen.m.code));

    auto& body=builder.group("BodyPart");
    builder.field(body,"Field.body_part",multiplier(readyValue(attack.weakpoint.multiplier)),
        attack.weakpoint.part!=0xFFFFFFFF?builder.badge("Status.estimate"):builder.badge("Status.unknown"),
        attack.weakpoint.multiplier.code==AttackPrediction::Code::Ready?"":
            builder.error(attack.weakpoint.multiplier.code));

    auto& armor=builder.group("ArmorRetention");
    if(full.count){
        for(unsigned i=0;i<full.count;++i){
            const auto& bucket=full.buckets[i];
            builder.rawField(armor,"Armor "+identifier(bucket.typeId),percentage(bucket.armorRetention),
                bucket.bypassedArmor?builder.badge("Status.bypass"):(bucket.physicalMerged?builder.badge("Status.merged"):builder.badge("Status.measured")),
                std::isfinite(bucket.armorRetention)?"":builder.error(bucket.code));
        }
    }else{
        builder.field(armor,"Field.armor_unavailable","--",builder.badge("Status.unknown"),builder.error(full.blocker));
    }

    auto& incoming=builder.group("IncomingEP36");
    builder.field(incoming,"Field.ep36",multiplier(readyValue(attack.incoming.multiplier)),
        attack.incoming.multiplier.code==AttackPrediction::Code::Ready?builder.badge("Status.ready"):builder.badge("Status.unknown"),
        attack.incoming.multiplier.code==AttackPrediction::Code::Ready?"":
            builder.error(attack.incoming.multiplier.code));

    auto& projectile=builder.group("PerProjectile");
    builder.field(projectile,"Field.per_projectile",full.projectileReady?damage(full.perProjectile):"--",
        predictionBadge(text,view),finalError(view));
    auto& shot=builder.group("PerShot");
    builder.field(shot,"Field.per_shot",full.projectileReady?damage(full.allProjectiles):"--",
        predictionBadge(text,view),finalError(view));

    if(mode!=DisplayMode::Simple){
        auto& ep35=builder.group("EP35");
        builder.field(ep35,"Field.ep35",multiplier(chosen.mBreakdown->ep35),
            builder.badge("Status.factor"),std::isfinite(chosen.mBreakdown->ep35)?"":builder.error(chosen.m.code));

        auto& rawBody=builder.group("RawBodyPart");
        builder.field(rawBody,"Field.w0",multiplier(invalidSnapshot(attack.weakpoint.multiplier.code)?CombatMath::unknown:attack.weakpoint.raw),
            builder.badge("Status.raw"),std::isfinite(attack.weakpoint.raw)?"":builder.error(attack.weakpoint.multiplier.code));

        auto& beforeResistance=builder.group("ResistanceBefore");
        auto& afterResistance=builder.group("ResistanceAfter");
        auto& ep94=builder.group("EP94");
        for(unsigned i=0;i<attack.incoming.count;++i){
            const auto& type=attack.incoming.types[i];
            builder.rawField(beforeResistance,"Before "+identifier(type.id),resistance(type.resistance.beforeEp37),
                type.resistance.applicable?builder.badge("Status.measured"):builder.badge("Status.not_applicable"),
                std::isfinite(type.resistance.beforeEp37)?"":builder.error(type.resistance.code));
            builder.rawField(afterResistance,"After "+identifier(type.id),resistance(type.resistance.afterEp37),
                type.resistance.ep37Applied?builder.badge("Status.ep37"):builder.badge("Status.measured"),
                std::isfinite(type.resistance.afterEp37)?"":builder.error(type.resistance.code));
            builder.rawField(ep94,"EP94 "+identifier(type.id),multiplier(type.channel.typeMultiplier),
                type.code==AttackPrediction::Code::Ready?builder.badge("Status.ready"):builder.badge("Status.unknown"),
                std::isfinite(type.channel.typeMultiplier)?"":builder.error(type.code));
        }
        if(!attack.incoming.count){
            builder.field(beforeResistance,"Field.resistance_unavailable","--",
                builder.badge("Status.unknown"),builder.error(attack.incoming.resistanceCode));
            builder.field(afterResistance,"Field.resistance_unavailable","--",
                builder.badge("Status.unknown"),builder.error(attack.incoming.resistanceCode));
            builder.field(ep94,"Field.ep94_unavailable","--",
                builder.badge("Status.unknown"),builder.error(attack.incoming.typesCode));
        }

        auto& preArmor=builder.group("PreArmor");
        auto& postArmor=builder.group("PostArmor");
        auto& preRange=builder.group("PreRange");
        for(unsigned i=0;i<full.count;++i){
            const auto& bucket=full.buckets[i];
            builder.rawField(preArmor,"Pre-armor "+identifier(bucket.typeId),damage(bucket.damage),
                builder.badge("Status.measured"),std::isfinite(bucket.damage)?"":builder.error(bucket.code));
            builder.rawField(postArmor,"Post-armor "+identifier(bucket.typeId),damage(bucket.afterArmor),
                builder.badge("Status.measured"),std::isfinite(bucket.afterArmor)?"":builder.error(bucket.code));
            builder.rawField(preRange,"Pre-range "+identifier(bucket.typeId),damage(bucket.postIncoming),
                builder.badge("Status.measured"),std::isfinite(bucket.postIncoming)?"":builder.error(bucket.code));
        }
        if(!full.count){
            builder.field(preArmor,"Field.pre_armor_unavailable","--",builder.badge("Status.unknown"),builder.error(full.blocker));
            builder.field(postArmor,"Field.post_armor_unavailable","--",builder.badge("Status.unknown"),builder.error(full.blocker));
            builder.field(preRange,"Field.pre_range_unavailable","--",builder.badge("Status.unknown"),builder.error(full.blocker));
        }

        auto& vats=builder.group("VATSDistance");
        const float vatsDistance=view.locked.effectiveDistance*0.0468f;
        builder.field(vats,"Field.vats_distance",
            view.vats==Distance::Status::Ready?distance(vatsDistance)+" Range units":"--",
            view.vats==Distance::Status::Ready?builder.badge("Status.measured"):Distance::reason(view.vats),{});

        auto& q=builder.group("TypeAdditive");
        const bool defaultQKnown=baseInputs.defaultQ.state!=AttackPrediction::DamageInputState::Unknown&&
            std::isfinite(baseInputs.defaultQ.value);
        builder.field(q,"Field.q_default",defaultQKnown?multiplier(baseInputs.defaultQ.value):"--",
            baseInputs.defaultQ.state==AttackPrediction::DamageInputState::Ready?builder.badge("Status.ready"):builder.badge("Status.unknown"),
            defaultQKnown?"":builder.error(baseInputs.defaultQ.code));
        for(unsigned i=0;i<baseInputs.count;++i){
            const auto& type=baseInputs.types[i];
            const bool known=type.q.state!=AttackPrediction::DamageInputState::Unknown&&std::isfinite(type.q.value);
            builder.rawField(q,"q "+identifier(type.id),known?multiplier(type.q.value):"--",
                type.q.state==AttackPrediction::DamageInputState::Ready?builder.badge("Status.ready"):builder.badge("Status.unknown"),
                known?"":builder.error(type.q.code));
        }

        addErrors(builder,view,text);
    }

    if(mode==DisplayMode::Diagnostic){
        auto& ids=builder.group("FormIds");
        builder.field(ids,"Field.player_id",identifier(attack.playerId));
        builder.field(ids,"Field.target_id",identifier(attack.targetId));
        builder.field(ids,"Field.weapon_id",identifier(attack.weaponId?attack.weaponId:attack.estimate.weaponId));
        builder.field(ids,"Field.module",address(attack.image.module),{}, {},true);

        auto& selected=builder.group("SelectedPart");
        builder.field(selected,"Field.selected_part",
            attack.weakpoint.part==0xFFFFFFFF?"--":countValue(attack.weakpoint.part));
        builder.field(selected,"Field.vats_index",countValue(view.locked.selectionIndex));
        builder.field(selected,"Field.vats_slot",countValue(view.locked.selectionSlot));

        auto& discriminator=builder.group("WeaponDiscriminator");
        builder.field(discriminator,"Field.discriminator",
            chosen.mBreakdown->weaponDiscriminator<0?"--":countValue(
                static_cast<std::uint32_t>(chosen.mBreakdown->weaponDiscriminator)));

        auto& context=builder.group("AttackContext");
        builder.field(context,"Field.scenario",text.get("Value.scenario"));
        std::string assumptions;
        const auto bits=attack.estimate.assumptions;
        if(bits&AttackPrediction::H01)assumptions+="H01 ";
        if(bits&AttackPrediction::H02)assumptions+="H02 ";
        if(bits&AttackPrediction::H03)assumptions+="H03 ";
        if(bits&AttackPrediction::H04)assumptions+="H04 ";
        if(bits&AttackPrediction::H05)assumptions+="H05 ";
        if(bits&AttackPrediction::H06)assumptions+="H06";
        if(assumptions.empty())assumptions=text.get("Status.none");
        builder.field(context,"Field.assumptions",assumptions);

        auto& n=builder.group("ProjectileCount");
        builder.field(n,"Field.projectiles",full.projectiles?countValue(full.projectiles):"--");

        auto& strict=builder.group("StrictAM");
        builder.field(strict,"Field.strict_a",multiplier(readyValue(attack.additive)),
            modeBadge(text,attack.additive.code),builder.error(attack.additive.code));
        builder.field(strict,"Field.strict_m",multiplier(readyValue(attack.multiplicative)),
            modeBadge(text,attack.multiplicative.code),builder.error(attack.multiplicative.code));

        auto& seeds=builder.group("Seeds");
        builder.field(seeds,"Field.strict_a_seed",multiplier(attack.breakdown.additiveSeed));
        builder.field(seeds,"Field.strict_m_seed",multiplier(attack.breakdown.multiplicativeSeed));
        builder.field(seeds,"Field.estimate_a_seed",multiplier(attack.estimate.breakdown.additiveSeed));
        builder.field(seeds,"Field.estimate_m_seed",multiplier(attack.estimate.breakdown.multiplicativeSeed));

        auto& additions=builder.group("AdditiveContributions");
        const auto& aBreakdown=*chosen.aBreakdown;
        const auto& mBreakdown=*chosen.mBreakdown;
        const std::array<std::pair<const char*,float>,9> aTerms{{
            {"A.seed",aBreakdown.additiveSeed},
            {"A.firing",aBreakdown.firingBonus},
            {"A.ap",aBreakdown.apBonus},
            {"A.power",aBreakdown.powerBonus},
            {"A.proximity",aBreakdown.proximityBonus},
            {"A.received",aBreakdown.receivedBonus},
            {"A.state",aBreakdown.stateBonus},
            {"A.part",aBreakdown.partBonus},
            {"A.consecutive",aBreakdown.consecutiveBonus}
        }};
        for(const auto& term:aTerms)
            builder.field(additions,term.first,multiplier(term.second),{},
                std::isfinite(term.second)?"":builder.error(chosen.a.code));
        builder.field(additions,"A.ep167",multiplier(aBreakdown.ep167Contribution),{},
            std::isfinite(aBreakdown.ep167Contribution)?"":builder.error(AttackPrediction::Code::Ep167));

        auto& factors=builder.group("MultiplicativeFactors");
        const std::array<std::pair<const char*,float>,13> mTerms{{
            {"M.seed",mBreakdown.multiplicativeSeed},
            {"M.source_scale",mBreakdown.sourceScale},
            {"M.ep35",mBreakdown.ep35},
            {"M.weapon_index",mBreakdown.weaponIndexFactor},
            {"M.weapon_effect",mBreakdown.weaponEffectFactor},
            {"M.attack_damage",mBreakdown.attackDamageMult},
            {"M.pvp",mBreakdown.pvpFactor},
            {"M.shot_count",mBreakdown.shotCountFactor},
            {"M.fsource",mBreakdown.fsourceFactor},
            {"M.target",mBreakdown.targetFactor},
            {"M.context",mBreakdown.contextFactor},
            {"M.sneak",mBreakdown.sneakFactor},
            {"M.critical",mBreakdown.criticalFactor}
        }};
        for(const auto& term:mTerms)
            builder.field(factors,term.first,multiplier(term.second),{},
                std::isfinite(term.second)?"":builder.error(chosen.m.code));

        auto& modifiers=builder.group("BodyPartModifiers");
        builder.field(modifiers,"Field.w_raw",multiplier(attack.weakpoint.raw));
        builder.field(modifiers,"Field.w_ep204",multiplier(attack.weakpoint.afterEp204));
        builder.field(modifiers,"Field.w_ep196",multiplier(attack.weakpoint.afterEp196));
        builder.field(modifiers,"Field.w_final",multiplier(attack.weakpoint.multiplier.value));

        auto& contributionGroup=builder.group("ResistanceContributions");
        for(unsigned i=0;i<attack.incoming.count;++i){
            const auto& type=attack.incoming.types[i];
            if(!type.resistance.applicable)continue;
            const auto* trace=resistanceTrace(view,type.id);
            const std::string prefix=identifier(type.id)+" ";
            builder.field(contributionGroup,"Resistance.primary",prefix+stepValue(trace,AttackPrediction::ResistanceStage::PrimaryTemplate),
                {},stepCode(trace,AttackPrediction::ResistanceStage::PrimaryTemplate));
            builder.field(contributionGroup,"Resistance.secondary",prefix+stepValue(trace,AttackPrediction::ResistanceStage::SecondaryTemplate),
                {},stepCode(trace,AttackPrediction::ResistanceStage::SecondaryTemplate));
            builder.field(contributionGroup,"Resistance.effects",prefix+stepValue(trace,AttackPrediction::ResistanceStage::MatchingEffects),
                {},stepCode(trace,AttackPrediction::ResistanceStage::MatchingEffects));
            builder.field(contributionGroup,"Resistance.equipment",prefix+stepValue(trace,AttackPrediction::ResistanceStage::EquipmentContribution),
                {},stepCode(trace,AttackPrediction::ResistanceStage::EquipmentContribution));
            builder.field(contributionGroup,"Resistance.scale",prefix+stepValue(trace,AttackPrediction::ResistanceStage::SourceScale),
                {},stepCode(trace,AttackPrediction::ResistanceStage::SourceScale));
            builder.field(contributionGroup,"Resistance.before_ep37",prefix+stepValue(trace,AttackPrediction::ResistanceStage::BeforeEp37),
                {},stepCode(trace,AttackPrediction::ResistanceStage::BeforeEp37));
            builder.field(contributionGroup,"Resistance.after_ep37",prefix+stepValue(trace,AttackPrediction::ResistanceStage::Ep37Fold),
                {},stepCode(trace,AttackPrediction::ResistanceStage::Ep37Fold));
        }
        if(!contributionGroup.fields.size())
            builder.field(contributionGroup,"Field.resistance_contributions_unavailable","--",
                builder.badge("Status.unknown"),builder.error(attack.incoming.resistanceCode));

        auto& image=builder.group("ImageValidation");
        builder.field(image,"Field.image_version",gameVersion,
            attack.image.verified?text.get("Status.verified"):text.get("Status.failed"));
        builder.field(image,"Field.image_hash",expectedImageSha256,{},attack.image.verified?"":"V01",true);
        builder.field(image,"Field.image_module",address(attack.image.module));
        builder.field(image,"Field.image_size",address(attack.image.imageSize));

        auto& reads=builder.group("MemoryReads");
        const std::uint64_t totalReads=static_cast<std::uint64_t>(view.readCalls)+attack.reads+
            attack.estimate.reads+attack.weakpoint.reads+attack.incoming.reads+view.retention.readCalls;
        const std::uint64_t totalBytes=static_cast<std::uint64_t>(view.readBytes)+attack.bytes+
            attack.estimate.bytes+attack.weakpoint.bytes+attack.incoming.bytes+view.retention.readBytes;
        builder.field(reads,"Field.reads_total",countValue(totalReads)+" / "+countValue(totalBytes));
        builder.field(reads,"Field.reads_strict",countValue(attack.reads)+" / "+countValue(attack.bytes));
        builder.field(reads,"Field.reads_estimate",countValue(attack.estimate.reads)+" / "+countValue(attack.estimate.bytes));
        builder.field(reads,"Field.reads_body_part",countValue(attack.weakpoint.reads)+" / "+countValue(attack.weakpoint.bytes));
        builder.field(reads,"Field.reads_incoming",countValue(attack.incoming.reads)+" / "+countValue(attack.incoming.bytes));
        builder.field(reads,"Field.reads_range",countValue(view.retention.readCalls)+" / "+countValue(view.retention.readBytes));
        builder.field(reads,"Field.reads_distance",countValue(view.readCalls)+" / "+countValue(view.readBytes));

        auto& guards=builder.group("Guards");
        const auto summary=Diagnostics::summarizeGuards(attack);
        const auto kept=summary.kept,duplicates=summary.duplicates,dataChanges=summary.changes,unknowns=summary.unknowns;
        const bool failedGuard=summary.failed,incompleteGuard=summary.incomplete,verified=summary.verified;
        const bool hasSample=attack.sampledAt!=0;
        const auto consistency=dataStale?text.get("Status.stale"):
            (!hasSample?text.get("Status.unknown"):
            (failedGuard||dataChanges?text.get("Status.failed"):
            (!verified||incompleteGuard?text.get("Status.unknown"):text.get("Status.pass"))));
        builder.field(guards,"Field.guards_total",countValue(kept));
        builder.field(guards,"Field.guards_duplicates",countValue(duplicates));
        builder.field(guards,"Field.guards_changes",countValue(dataChanges));
        builder.field(guards,"Field.guards_unknown",countValue(unknowns));
        builder.field(guards,"Field.guards_consistency",consistency,consistency);

        auto& timing=builder.group("Sampling");
        builder.field(timing,"Field.sample_duration",number(static_cast<float>(attack.sampleDurationMs),1)+" ms");
        const float age=hasSample&&now>=attack.sampledAt?static_cast<float>(now-attack.sampledAt):-1.0f;
        builder.field(timing,"Field.sample_age",age>=0?number(age,1)+" ms":"--",
            age>=0&&age<=static_cast<float>(liveSampleAgeLimitMs)?builder.badge("Status.live"):builder.badge("Status.stale"));
        builder.field(timing,"Field.sample_tick",attack.sampledAt?countValue(attack.sampledAt):"--");
    }

    return builder.take();
}
}
