#define NOMINMAX
#include <Windows.h>
#include "../src/more_combat_info/diagnostics/diagnostics.h"
#include "../src/more_combat_info/diagnostics_path.h"
#include "../src/more_combat_info/strings.h"
#include "../src/more_combat_info/ui_model.h"
#include "../src/more_combat_info/default_text.h"
#include "../src/more_combat_info/sampler.h"
#include "../src/more_combat_info/ui.h"
#include "../src/runtime/frontend.h"
#include "../src/charge_time/attack_prediction.h"
#include <cmath>
#include <clocale>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>
#include <thread>

namespace {
int checks=0;
void check(bool value,const std::string& message) {
    ++checks;
    if(!value)throw std::runtime_error(message);
}
const MoreCombatInfo::Group& group(const std::vector<MoreCombatInfo::Group>& groups,
                                   const std::string& id) {
    for(const auto& value:groups)if(value.id==id)return value;
    throw std::runtime_error("missing group: "+id);
}
const MoreCombatInfo::Field* field(const MoreCombatInfo::Group& value,const std::string& prefix) {
    for(const auto& item:value.fields)
        if(item.label.rfind(prefix,0)==0)return &item;
    return nullptr;
}
const MoreCombatInfo::Field& requiredField(const MoreCombatInfo::Group& value,
                                           const std::string& prefix) {
    const auto* found=field(value,prefix);
    check(found!=nullptr,"missing field: "+prefix);
    return *found;
}
std::string readText(const std::filesystem::path& path) {
    std::ifstream input(path,std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(input),{});

    text.erase(std::remove(text.begin(),text.end(),'\r'),text.end());
    return text;
}
}

int main(int argc,char** argv) {
    try {
        const std::filesystem::path root=argc>1?argv[1]:".";
        const auto language=root/"lang"/"en-US.ini";
        const auto raw=readText(language);
        check(!raw.empty(),"language resource is empty");
        check(std::all_of(raw.begin(),raw.end(),[](unsigned char c){return c<0x80;}),
            "language resource contains non-ASCII text");

        MoreCombatInfo::TextCatalog text;
        std::string textError;
        check(text.contains("Hud.title"),"compiled English fallback missing");
        check(!text.load((root/"missing-language-test.ini").wstring(),textError)&&
            text.contains("Hud.title"),"missing language resource destroyed usable English UI");
        check(std::string(MoreCombatInfo::defaultEnglish).find(raw)!=std::string::npos,
            "built-in English differs from the packaged catalog");
        check(text.load(language.wstring(),textError),"language resource load failed: "+textError);
        check(text.size()>180,"language catalog is unexpectedly small");
        {

            const auto pollIni=std::filesystem::temp_directory_path()/
                ("mci-frontend-poll-"+std::to_string(GetCurrentProcessId())+".ini");
            {
                std::ofstream output(pollIni);
                output<<"[Product]\nEnabled=1\n[Display]\nOnlyInVats=1\n[Diagnostics]\nEnabled=0\n";
            }
            LabUi::State pollState;
            check(LabRuntime::Frontend::configure(pollIni.wstring(),pollState),
                "frontend configuration reads the product INI");
            LabRuntime::Frontend::beforeFrame(pollState,false);
            check(pollState.distanceSnapshot.sampledAt!=0,
                "Present-side frontend publishes a sample on its first poll");
            check(pollState.stopRequested&&pollState.distanceSnapshot.vats==Distance::Status::UnsupportedImage,
                "unsupported host image immediately latches silent stop");
            MoreCombatInfo::Sampler unsupportedSampler;
            Distance::Snapshot firstUnsupported{},secondUnsupported{};
            check(unsupportedSampler.poll(1000,firstUnsupported)&&unsupportedSampler.unsupported(),
                "sampler reports unsupported image once");
            check(!unsupportedSampler.poll(5000,secondUnsupported),
                "unsupported sampler latches closed and never retries");
            LabRuntime::Frontend::stop();
            std::error_code ignored;
            std::filesystem::remove(pollIni,ignored);
        }
        const std::array<const char*,35> groupIds{{
            "RangeRetention","BaseDamage","Additive","Multiplicative","BodyPart",
            "ArmorRetention","IncomingEP36","PerProjectile","PerShot","EP35",
            "RawBodyPart","ResistanceBefore","ResistanceAfter","EP94","PreArmor",
            "PostArmor","PreRange","VATSDistance","TypeAdditive","Errors","FormIds",
            "SelectedPart","WeaponDiscriminator","AttackContext","ProjectileCount",
            "StrictAM","Seeds","AdditiveContributions","MultiplicativeFactors",
            "BodyPartModifiers","ResistanceContributions","ImageValidation",
            "MemoryReads","Guards","Sampling"
        }};
        for(const auto* id:groupIds)check(text.contains(std::string("Group.")+id),
            std::string("missing group text: ")+id);
        for(unsigned i=0;i<=static_cast<unsigned>(AttackPrediction::Code::Invalid);++i){
            const auto* name=AttackPrediction::code(static_cast<AttackPrediction::Code>(i));
            if(std::string(name)=="OK")continue;
            check(text.contains(std::string("Error.")+name),
                std::string("missing error description: ")+name);
        }

        check(MoreCombatInfo::parseDisplayMode("Simple")==MoreCombatInfo::DisplayMode::Simple,
            "Simple mode parse failed");
        check(MoreCombatInfo::parseDisplayMode("Detailed")==MoreCombatInfo::DisplayMode::Detailed,
            "Detailed mode parse failed");
        check(MoreCombatInfo::parseDisplayMode("Diagnostic")==MoreCombatInfo::DisplayMode::Diagnostic,
            "Diagnostic mode parse failed");
        check(MoreCombatInfo::parseDisplayMode("invalid")==MoreCombatInfo::DisplayMode::Simple,
            "invalid mode did not fall back to Simple");
        check(MoreCombatInfo::visibleGroupCount(MoreCombatInfo::DisplayMode::Simple)==9,
            "Simple group count is not nine");
        check(MoreCombatInfo::visibleGroupCount(MoreCombatInfo::DisplayMode::Detailed)==20,
            "Detailed group count is not twenty");
        check(MoreCombatInfo::visibleGroupCount(MoreCombatInfo::DisplayMode::Diagnostic)==35,
            "Diagnostic group count is not thirty-five");
        {
            MoreCombatInfo::PollStats histogram;
            histogram.add(false,0);histogram.add(false,99);histogram.add(false,100);histogram.add(false,250);
            histogram.add(true,10000);
            check(histogram.withoutTarget.count==4&&histogram.withoutTarget.buckets[0]==2&&
                  histogram.withoutTarget.buckets[1]==1&&histogram.withoutTarget.buckets[2]==1&&
                  histogram.withoutTarget.maxUs==250,"poll histogram bucket boundaries");
            check(histogram.withTarget.count==1&&histogram.withTarget.buckets[7]==1,
                "poll histogram target split");
        }

        Distance::Snapshot empty{};
        empty.attack.weakpoint.multiplier.code=AttackPrediction::Code::Part;
        empty.attack.fullDamage.blocker=AttackPrediction::Code::FinalDamage;
        empty.retention.status=DamageRetention::Status::NoTarget;
        const auto simple=MoreCombatInfo::buildViewModel(empty,text,
            MoreCombatInfo::DisplayMode::Simple,0);
        const auto detailed=MoreCombatInfo::buildViewModel(empty,text,
            MoreCombatInfo::DisplayMode::Detailed,0);
        const auto diagnostic=MoreCombatInfo::buildViewModel(empty,text,
            MoreCombatInfo::DisplayMode::Diagnostic,0);
        check(simple.size()==9&&detailed.size()==20&&diagnostic.size()==35,
            "view model does not grow by the required 9/11/15 groups");
        for(std::size_t i=0;i<simple.size();++i)check(simple[i].id==detailed[i].id,
            "Detailed mode does not preserve the Simple group order");
        for(std::size_t i=0;i<detailed.size();++i)check(detailed[i].id==diagnostic[i].id,
            "Diagnostic mode does not preserve the Detailed group order");
        for(std::size_t i=0;i<diagnostic.size();++i){
            check(diagnostic[i].id==groupIds[i],"view model group order differs from the required manifest");
            check(diagnostic[i].title==text.get(std::string("Group.")+groupIds[i]),
                "group title is not sourced from the English catalog");
            check(!diagnostic[i].fields.empty(),"required group has no display row: "+diagnostic[i].id);
        }
        check(requiredField(group(simple,"ArmorRetention"),"Armor retention").value=="--",
            "Simple Armor Damage Retention placeholder was omitted");
        check(requiredField(group(detailed,"ResistanceBefore"),"Resistance").value=="--",
            "Detailed Resistance Before Penetration placeholder was omitted");
        check(requiredField(group(detailed,"ResistanceAfter"),"Resistance").value=="--",
            "Detailed Resistance After Penetration placeholder was omitted");
        check(requiredField(group(detailed,"EP94"),"Damage-Type Incoming Multiplier EP94").value=="--",
            "Detailed EP94 placeholder was omitted");
        check(requiredField(group(detailed,"PreArmor"),"Pre-Armor Damage").value=="--",
            "Detailed Pre-Armor Damage placeholder was omitted");
        check(requiredField(group(detailed,"PostArmor"),"Post-Armor Damage").value=="--",
            "Detailed Post-Armor Damage placeholder was omitted");
        check(requiredField(group(detailed,"PreRange"),"Pre-Range-Falloff Damage").value=="--",
            "Detailed Pre-Range-Falloff Damage placeholder was omitted");
        check(requiredField(group(diagnostic,"ResistanceContributions"),
            "Resistance contributions").value=="--",
            "Diagnostic resistance contribution placeholder was omitted");
        const auto& emptyBody=group(simple,"BodyPart");
        const auto& bodyValue=requiredField(emptyBody,"Body Part Damage Multiplier W");
        check(bodyValue.value=="--","invalid W did not display --");
        check(bodyValue.errorCode=="W03","Simple mode did not expose the W03 error code");
        const auto& detailedBody=requiredField(group(detailed,"BodyPart"),"Body Part Damage Multiplier W");
        check(detailedBody.errorCode=="W03",
            "Detailed mode did not expose the W03 error code");
        check(requiredField(group(diagnostic,"BodyPart"),"Body Part Damage Multiplier W").errorCode=="W03",
            "Diagnostic mode did not expose the W03 error code");
        const auto& emptyRange=requiredField(group(simple,"RangeRetention"),"Range Damage Retention R");
        check(emptyRange.value=="--"&&emptyRange.errorCode=="No VATS Actor target",
            "Simple mode hid the R failure reason");
        const auto& emptyProjectile=requiredField(group(simple,"PerProjectile"),
            "Predicted Damage per Projectile");
        check(emptyProjectile.value=="--"&&emptyProjectile.errorCode=="F01",
            "Simple mode hid the per-projectile final error code");

        Distance::Snapshot snapshot{};
        auto& attack=snapshot.attack;
        attack.playerId=0x00000001;
        attack.targetId=0x00000002;
        attack.weaponId=0x00186171;
        snapshot.locked.formId=attack.targetId;
        snapshot.locked.selectionIndex=4;
        snapshot.locked.selectionSlot=7;
        snapshot.locked.effectiveDistance=123.44f;
        snapshot.vats=Distance::Status::Ready;
        snapshot.retention.status=DamageRetention::Status::Ready;
        snapshot.retention.value=0.1234f;
        attack.additive={1.2f,AttackPrediction::Code::Ready};
        attack.multiplicative={1.23456f,AttackPrediction::Code::Ready};
        attack.estimate.additive={1.2f,AttackPrediction::Code::Ready};
        attack.estimate.multiplicative={1.23456f,AttackPrediction::Code::Ready};
        attack.estimate.mSeed={1.0f,AttackPrediction::Code::Ready};
        attack.estimate.sourceScale={1.0f,AttackPrediction::Code::Ready};
        attack.breakdown.weaponDiscriminator=9;
        attack.breakdown.additiveSeed=1.0f;
        attack.breakdown.multiplicativeSeed=1.0f;
        attack.breakdown.sourceScale=1.0f;
        attack.breakdown.ep35=1.1f;
        attack.breakdown.weaponIndexFactor=1.0f;
        attack.breakdown.weaponEffectFactor=1.0f;
        attack.breakdown.attackDamageMult=1.0f;
        attack.breakdown.pvpFactor=1.0f;
        attack.breakdown.shotCountFactor=1.0f;
        attack.breakdown.fsourceFactor=1.0f;
        attack.breakdown.targetFactor=1.0f;
        attack.weakpoint={ {1.25f,AttackPrediction::Code::Ready},2.0f,2.4f,1.25f,
            0,0,attack.weaponId,attack.targetId,0,0,"test" };
        attack.weakpoint.part=0;
        attack.incoming.count=1;
        attack.incoming.typesCode=AttackPrediction::Code::Ready;
        attack.incoming.resistanceCode=AttackPrediction::Code::Ready;
        attack.incoming.multiplier={1.4f,AttackPrediction::Code::Ready};
        attack.incoming.types[0].id=0x00060A87;
        attack.incoming.types[0].code=AttackPrediction::Code::Ready;
        attack.incoming.types[0].resistance.applicable=true;
        attack.incoming.types[0].resistance.kind=AttackPrediction::ResistanceKind::Physical;
        attack.incoming.types[0].resistance.beforeEp37=42.126f;
        attack.incoming.types[0].resistance.afterEp37=40.126f;
        attack.incoming.types[0].resistance.code=AttackPrediction::Code::Ready;
        attack.incoming.types[0].channel.typeMultiplier=1.25f;
        attack.fullDamage.blocker=AttackPrediction::Code::Ready;
        attack.incoming.damage.count=1;
        attack.incoming.damage.defaultTypeId=0x00060A87;
        attack.incoming.damage.defaultBase={10.126f,AttackPrediction::DamageInputState::Ready,
            AttackPrediction::Code::Ready,AttackPrediction::ActorValueInputState::ReadNonzero,false,false};
        attack.incoming.damage.defaultQ={0.5f,AttackPrediction::DamageInputState::Ready,
            AttackPrediction::Code::Ready,AttackPrediction::ActorValueInputState::ReadNonzero,false,false};
        attack.incoming.damage.types[0].id=0x00060A87;
        attack.incoming.damage.types[0].base=20.126f;
        attack.incoming.damage.types[0].q={0.25f,AttackPrediction::DamageInputState::Ready,
            AttackPrediction::Code::Ready,AttackPrediction::ActorValueInputState::ReadNonzero,false,false};
        attack.incoming.damage.types[0].state=AttackPrediction::DamageInputState::Ready;
        attack.incoming.damage.types[0].baseCode=AttackPrediction::Code::Ready;
        attack.incoming.damage.defaultQ={0.5f,AttackPrediction::DamageInputState::Ready,
            AttackPrediction::Code::Ready,AttackPrediction::ActorValueInputState::ReadNonzero,false,false};
        attack.fullDamage.status=CombatMath::PredictionStatus::Estimate;
        attack.fullDamage.projectileReady=true;
        attack.fullDamage.estimated=true;
        attack.fullDamage.rangeRetention=0.1234f;
        attack.fullDamage.perProjectile=12.345f;
        attack.fullDamage.allProjectiles=61.725f;
        attack.fullDamage.projectiles=5;
        attack.fullDamage.count=1;
        attack.fullDamage.buckets[0].typeId=0x00060A87;
        attack.fullDamage.buckets[0].code=AttackPrediction::Code::Ready;
        attack.fullDamage.buckets[0].damage=30.5f;
        attack.fullDamage.buckets[0].armorRetention=0.625f;
        attack.fullDamage.buckets[0].afterArmor=19.0625f;
        attack.fullDamage.buckets[0].postIncoming=20.125f;
        attack.sampledAt=GetTickCount64();
        attack.sampleStartedAt=attack.sampledAt-25;
        attack.sampleDurationMs=25;
        attack.image.verified=true;
        attack.image.module=0x140000000ull;
        attack.image.imageSize=0x0756C000;
        attack.incoming.damage.gateCode=AttackPrediction::Code::Ready;

        const auto populated=MoreCombatInfo::buildViewModel(snapshot,text,
            MoreCombatInfo::DisplayMode::Diagnostic,attack.sampledAt+50);
        check(requiredField(group(populated,"RangeRetention"),"Range Damage Retention R").value=="12.3%",
            "percentage precision is not one decimal");
        check(requiredField(group(populated,"Additive"),"A,").value=="1.200",
            "multiplier precision is not three decimals");
        check(requiredField(group(populated,"BaseDamage"),"Base damage B").value=="10.13",
            "damage precision is not two decimals");
        check(requiredField(group(populated,"PerProjectile"),"Predicted Damage per Projectile").badge=="ESTIMATE",
            "candidate damage lost its ESTIMATE status");
        check(requiredField(group(populated,"VATSDistance"),"VATS Effective Distance").value=="5.8 Range units",
            "VATS distance precision is not one decimal");
        check(requiredField(group(populated,"FormIds"),"Player FormID").value=="00000001",
            "diagnostic player FormID missing");
        check(requiredField(group(populated,"ProjectileCount"),"Projectile Count").value=="5",
            "diagnostic projectile count missing");
        check(requiredField(group(populated,"ImageValidation"),"Game version").badge=="VERIFIED",
            "image verification status missing");
        check(requiredField(group(populated,"Sampling"),"Data age").value=="50.0 ms",
            "data age was not formatted in milliseconds");
        check(requiredField(group(populated,"Guards"),"Guard consistency").badge=="UNKNOWN",
            "unverified passes were reported as Guard PASS");
        (void)requiredField(group(populated,"Errors"),"No active errors");

        auto verified=snapshot;
        verified.attack.diagnostics.verificationReads=1;
        verified.attack.estimate.diagnostics.verificationReads=1;
        verified.attack.weakpoint.diagnostics.verificationReads=1;
        verified.attack.incoming.diagnostics.verificationReads=1;
        const auto verifiedView=MoreCombatInfo::buildViewModel(verified,text,
            MoreCombatInfo::DisplayMode::Diagnostic,attack.sampledAt+50);
        check(requiredField(group(verifiedView,"Guards"),"Guard consistency").badge=="PASS",
            "fully verified sample did not report Guard PASS");
        auto incomplete=verified;
        incomplete.attack.estimate.diagnostics.failureSection="test failure";
        const auto incompleteView=MoreCombatInfo::buildViewModel(incomplete,text,
            MoreCombatInfo::DisplayMode::Diagnostic,attack.sampledAt+50);
        check(requiredField(group(incompleteView,"Guards"),"Guard consistency").badge=="UNKNOWN",
            "a pass with an earlier read failure was reported as Guard PASS");
        auto contextFailure=snapshot;
        contextFailure.attack.incoming.diagnostics.failureReason="state keyword override method unavailable";

        const auto contextView=MoreCombatInfo::buildViewModel(contextFailure,text,
            MoreCombatInfo::DisplayMode::Detailed,attack.sampledAt+50);
        bool contextReason=false;
        for(const auto& field:group(contextView,"Errors").fields)
            if(field.errorCode=="C01"&&
               field.value.find("state keyword override method unavailable")!=std::string::npos)
                contextReason=true;
        check(contextReason,"Detailed failure row did not surface the literal C01 reason");

        const auto boundary=MoreCombatInfo::buildViewModel(snapshot,text,
            MoreCombatInfo::DisplayMode::Diagnostic,
            attack.sampledAt+MoreCombatInfo::liveSampleAgeLimitMs);
        check(requiredField(group(boundary,"Sampling"),"Data age").badge=="LIVE",
            "sample at the live-age boundary was marked stale");
        check(requiredField(group(boundary,"BaseDamage"),"Base damage B").value=="10.13",
            "live boundary sample withdrew a valid base value");

        const auto stale=MoreCombatInfo::buildViewModel(snapshot,text,
            MoreCombatInfo::DisplayMode::Diagnostic,
            attack.sampledAt+MoreCombatInfo::liveSampleAgeLimitMs+1);
        check(requiredField(group(stale,"Sampling"),"Data age").value=="2001.0 ms",
            "stale sample age was frozen");
        check(requiredField(group(stale,"Sampling"),"Data age").badge=="STALE",
            "expired sample was still marked LIVE");
        check(requiredField(group(stale,"BaseDamage"),"Base damage B").value=="--",
            "expired sample still displayed a base value");
        check(requiredField(group(stale,"Additive"),"A,").value=="--"&&
              requiredField(group(stale,"Multiplicative"),"M,").value=="--",
            "expired sample still displayed A or M");
        check(requiredField(group(stale,"PerProjectile"),"Predicted Damage per Projectile").value=="--",
            "expired sample still displayed predicted damage");
        check(requiredField(group(stale,"Guards"),"Guard consistency").badge=="STALE",
            "expired sample still claimed guard PASS");

        auto invalidated=snapshot;
        auto& invalidType=invalidated.attack.incoming.damage.types[0];
        invalidType.state=AttackPrediction::DamageInputState::Unknown;
        invalidType.baseCode=AttackPrediction::Code::Changed;
        invalidType.q.state=AttackPrediction::DamageInputState::Unknown;
        invalidType.q.code=AttackPrediction::Code::Changed;
        const auto invalidatedView=MoreCombatInfo::buildViewModel(invalidated,text,
            MoreCombatInfo::DisplayMode::Diagnostic,attack.sampledAt+50);
        const auto& invalidBase=requiredField(group(invalidatedView,"BaseDamage"),"B 00060A87");
        const auto& invalidQ=requiredField(group(invalidatedView,"TypeAdditive"),"q 00060A87");
        check(invalidBase.value=="--"&&invalidBase.badge=="UNKNOWN"&&invalidBase.errorCode=="R02",
            "finite old B survived an Unknown/R02 state");
        check(invalidQ.value=="--"&&invalidQ.badge=="UNKNOWN"&&invalidQ.errorCode=="R02",
            "finite old q survived an Unknown/R02 state");

        auto mixed=snapshot;
        mixed.attack.multiplicative={CombatMath::unknown,AttackPrediction::Code::Part};
        mixed.attack.estimate.additive={CombatMath::unknown,AttackPrediction::Code::TargetState};
        mixed.attack.estimate.multiplicative={1.7f,AttackPrediction::Code::Ready};
        const auto independent=MoreCombatInfo::buildViewModel(mixed,text,
            MoreCombatInfo::DisplayMode::Simple,attack.sampledAt+50);
        check(requiredField(group(independent,"Additive"),"A,").value=="1.200",
            "valid strict A was hidden by an unavailable strict M");
        check(requiredField(group(independent,"Multiplicative"),"M,").value=="1.700",
            "independent estimate M was hidden by an unavailable estimate A");

        auto failedFinite=snapshot;
        failedFinite.attack.additive={2.0f,AttackPrediction::Code::Seed};
        failedFinite.attack.estimate.additive={2.0f,AttackPrediction::Code::Seed};
        failedFinite.attack.multiplicative={3.0f,AttackPrediction::Code::SourceScale};
        failedFinite.attack.estimate.multiplicative={3.0f,AttackPrediction::Code::SourceScale};
        failedFinite.attack.weakpoint.multiplier={1.25f,AttackPrediction::Code::Part};
        failedFinite.attack.incoming.multiplier={1.4f,AttackPrediction::Code::Ep36};
        const auto failedSimple=MoreCombatInfo::buildViewModel(failedFinite,text,
            MoreCombatInfo::DisplayMode::Simple,attack.sampledAt+50);
        const auto failedDetailed=MoreCombatInfo::buildViewModel(failedFinite,text,
            MoreCombatInfo::DisplayMode::Detailed,attack.sampledAt+50);
        const auto failedDiagnostic=MoreCombatInfo::buildViewModel(failedFinite,text,
            MoreCombatInfo::DisplayMode::Diagnostic,attack.sampledAt+50);
        for(const auto* view:{&failedSimple,&failedDetailed,&failedDiagnostic}){
            const auto& failedA=requiredField(group(*view,"Additive"),"A,");
            const auto& failedM=requiredField(group(*view,"Multiplicative"),"M,");
            const auto& failedW=requiredField(group(*view,"BodyPart"),
                "Body Part Damage Multiplier W");
            const auto& failedEp36=requiredField(group(*view,"IncomingEP36"),
                "Incoming Damage Multiplier EP36");
            check(failedA.value=="--"&&failedA.errorCode=="A01",
                "finite failed A did not retain its original error code");
            check(failedM.value=="--"&&failedM.errorCode=="M04",
                "finite failed M did not retain its original error code");
            check(failedW.value=="--"&&failedW.errorCode=="W03",
                "finite failed W did not retain its original error code");
            check(failedEp36.value=="--"&&failedEp36.errorCode=="EP36",
                "finite failed EP36 did not retain its original error code");
        }

        auto isolatedFailure=failedFinite;
        isolatedFailure.attack.multiplicative={1.23456f,AttackPrediction::Code::Ready};
        isolatedFailure.attack.estimate.multiplicative={1.23456f,AttackPrediction::Code::Ready};
        const auto isolatedView=MoreCombatInfo::buildViewModel(isolatedFailure,text,
            MoreCombatInfo::DisplayMode::Simple,attack.sampledAt+50);
        check(requiredField(group(isolatedView,"Additive"),"A,").errorCode=="A01"&&
              requiredField(group(isolatedView,"Multiplicative"),"M,").value=="1.235"&&
              requiredField(group(isolatedView,"Multiplicative"),"M,").errorCode.empty(),
            "a failed A hid a valid M");

        auto partial=snapshot;
        partial.attack.incoming.damage.types[0].state=AttackPrediction::DamageInputState::Unknown;
        partial.attack.incoming.damage.types[0].q.code=AttackPrediction::Code::Av;
        partial.attack.incoming.damage.types[0].q.state=AttackPrediction::DamageInputState::Unknown;
        partial.attack.fullDamage.rangeRetention=CombatMath::unknown;
        partial.attack.fullDamage.projectileReady=false;
        partial.attack.additive={123.0f,AttackPrediction::Code::Changed};
        partial.attack.estimate.additive={123.0f,AttackPrediction::Code::Changed};
        const auto partialView=MoreCombatInfo::buildViewModel(partial,text,MoreCombatInfo::DisplayMode::Diagnostic,attack.sampledAt+50);
        check(requiredField(group(partialView,"BaseDamage"),"B 00060A87").value=="20.13",
            "known B was hidden by unknown q");
        check(requiredField(group(partialView,"TypeAdditive"),"q 00060A87").value=="--",
            "unknown q was presented as known");
        check(requiredField(group(partialView,"RangeRetention"),"Range Damage Retention R").value=="12.3%",
            "independent R was hidden by incomplete damage assembly");
        check(requiredField(group(partialView,"Additive"),"A,").value=="--",
            "finite invalid A was displayed as a valid result");
        check(requiredField(group(partialView,"PerProjectile"),"Predicted Damage per Projectile").value=="--",
            "unready candidate damage was displayed");
        const auto validSimple=MoreCombatInfo::buildViewModel(snapshot,text,
            MoreCombatInfo::DisplayMode::Simple,attack.sampledAt+50);
        const auto& simpleRange=group(validSimple,"RangeRetention");
        check(simpleRange.fields.size()==2&&
              simpleRange.fields[0].label=="VATS Effective Distance"&&
              simpleRange.fields[0].value=="5.8 Range units"&&
              simpleRange.fields[1].value=="12.3%",
            "Simple mode does not lead with the VATS distance row");
        for(const auto& value:{
            requiredField(group(validSimple,"RangeRetention"),"Range Damage Retention R"),
            requiredField(group(validSimple,"BaseDamage"),"Base damage B"),
            requiredField(group(validSimple,"Additive"),"A,"),
            requiredField(group(validSimple,"Multiplicative"),"M,"),
            requiredField(group(validSimple,"BodyPart"),"Body Part Damage Multiplier W"),
            requiredField(group(validSimple,"IncomingEP36"),"Incoming Damage Multiplier EP36"),
            requiredField(group(validSimple,"PerProjectile"),"Predicted Damage per Projectile"),
            requiredField(group(validSimple,"PerShot"),"Predicted Damage per Shot")})
            check(value.errorCode.empty(),"valid Simple parameter produced an extra error code");
        struct FailedReader : ReadOnly::Reader {
            mutable unsigned calls=0;
            ReadOnly::Result read(ReadOnly::Address,void*,std::size_t) const noexcept override {++calls;return {0,299};}
        } failed;
        const auto failedSample=MoreCombatInfo::collect(failed,0x140000000ull);
        const auto total=failedSample.readCalls+failedSample.attack.reads+failedSample.attack.estimate.reads+
            failedSample.attack.weakpoint.reads+failedSample.attack.incoming.reads+failedSample.retention.readCalls;
        check(failed.calls==total&&total>0,"sampler omitted actual Reader calls from published counters");
        check(!failedSample.locked.identityValid&&failedSample.retention.status!=DamageRetention::Status::Ready,
            "incomplete reads manufactured a valid target/range");

        const auto logDirectory=argc>2?std::filesystem::u8path(argv[2]).wstring():
            (std::filesystem::temp_directory_path()/
             ("more-combat-info-test-"+std::to_string(GetCurrentProcessId())+"-"+
              std::to_string(GetTickCount64()))).wstring();
        check(MoreCombatInfo::Diagnostics::configure(logDirectory,true),
            "diagnostic logger configuration failed");
        const auto ini=std::filesystem::path(logDirectory)/"hud-placement.ini";
        {
            std::ofstream output(ini);
            output<<"[Display]\nMode=Detailed\n[HUD]\nKeep=unchanged\n[Other]\nKey=value\n";
        }
        MoreCombatInfo::Configuration::ReadOnlyIni readOnlyIni(ini.wstring());
        const auto& readOnly=readOnlyIni.poll(0);
        check(readOnly.display.mode=="Detailed"&&readOnly.position==0&&readOnly.page==1,
            "read-only INI reads mode and defaults without writing");
        wchar_t kept[64]{};GetPrivateProfileStringW(L"Other",L"Key",L"",kept,64,ini.c_str());
        check(std::wstring(kept)==L"value","read-only INI polling preserves unrelated settings");
        mixed.attack.breakdown.additiveSeed=2.0f;
        mixed.attack.breakdown.ep35=3.0f;
        mixed.attack.estimate.breakdown.additiveSeed=7.0f;
        mixed.attack.estimate.breakdown.ep35=4.0f;
        auto logged=mixed;
        logged.attack.incoming.diagnostics.failureReason="synthetic failure reason";
        MoreCombatInfo::Diagnostics::writeSnapshot(logged);
        bool foundLog=false;
        for(const auto& entry:std::filesystem::directory_iterator(logDirectory))
            if(entry.is_regular_file()&&entry.path().extension()==".jsonl")foundLog=true;
        check(foundLog,"diagnostic JSONL was not created");
        namespace D=MoreCombatInfo::Diagnostics;
        check(D::status().state==D::State::Written&&D::status().bytes>0,"successful log write status missing");
        D::configure(L"",true);
        check(!D::warningText(snapshot.attack).empty(),"configuration errors are not observable");
        const auto faultRoot=std::filesystem::path(logDirectory)/"log-failures";
        D::configure(faultRoot.wstring(),false);D::trace("disabled",8);D::writeSnapshot(snapshot);
        check(D::status().state==D::State::Disabled&&!std::filesystem::exists(faultRoot),"disabled logs touched the filesystem");
        D::configure((faultRoot/"capacity").wstring(),true,1);D::writeSnapshot(snapshot);
        check(D::status().state==D::State::Capacity,"capacity limit not reported");
        const auto autoDirectory=std::filesystem::path(logDirectory)/"auto-created"/"nested";
        check(!std::filesystem::exists(autoDirectory),"auto-create fixture already exists");
        check(D::configure(autoDirectory.wstring(),true),"auto-create logger configuration failed");
        constexpr char overlayTrace[]="overlay-directory-test\n";
        D::trace(overlayTrace,sizeof(overlayTrace)-1);D::writeSnapshot(mixed);
        unsigned jsonlFiles=0,overlayFiles=0,otherFiles=0;
        for(const auto& entry:std::filesystem::directory_iterator(autoDirectory)){
            if(!entry.is_regular_file())continue;
            const auto name=entry.path().filename().wstring();
            if(entry.path().extension()==L".jsonl")++jsonlFiles;
            else if(name.rfind(L"overlay-",0)==0&&entry.path().extension()==L".log")++overlayFiles;
            else ++otherFiles;
        }
        check(jsonlFiles==1&&overlayFiles==1&&otherFiles==0,
            "JSONL and overlay diagnostics did not share the auto-created directory");
        std::filesystem::create_directories(faultRoot);
        const auto blocked=faultRoot/"file-not-directory";{std::ofstream file(blocked);file<<"x";}
        D::configure(blocked.wstring(),true);D::writeSnapshot(snapshot);
        check(D::status().state==D::State::DirectoryFailed&&D::status().error,"directory failure not reported");
        const auto opening=faultRoot/"opening";D::configure(opening.wstring(),true);D::writeSnapshot(snapshot);
        const auto logFile=std::filesystem::directory_iterator(opening)->path();
        const HANDLE exclusive=CreateFileW(logFile.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
        check(exclusive!=INVALID_HANDLE_VALUE,"open-failure fixture lock");Sleep(1050);D::writeSnapshot(snapshot);
        check(D::status().state==D::State::OpenFailed&&D::status().error,"file-open failure not reported");CloseHandle(exclusive);
        Sleep(1050);D::writeSnapshot(snapshot);
        check(D::status().state==D::State::Written&&D::status().lastFailure&&D::status().failures,
            "log recovery lost the previous failure evidence");
        for(bool shortWrite:{false,true}){
            const auto beforeA=snapshot.attack.additive.value,beforeM=snapshot.attack.multiplicative.value;
            D::configure((faultRoot/(shortWrite?"short":"write")).wstring(),true);D::testFailWrite(shortWrite);D::writeSnapshot(snapshot);
            check(D::status().state==D::State::WriteFailed,"write/short-write failure not reported");
            check(!D::warningText(snapshot.attack).empty(),"log failure not visible to HUD");
            check(snapshot.attack.additive.value==beforeA&&snapshot.attack.multiplicative.value==beforeM,
                "diagnostic failure modified combat results");
            if(shortWrite){const auto failures=D::status().failures;D::writeSnapshot(snapshot);
                check(D::status().failures==failures&&D::status().bytes==1,"short-write journal continued appending after corruption");}
        }
        auto guardCase=verified.attack;
        guardCase.weakpoint.diagnostics.verificationReads=0;
        check(!D::summarizeGuards(guardCase).verified&&!D::summarizeGuards(guardCase).failed,"incomplete W Guards treated as success/failure");
        guardCase.weakpoint.diagnostics.verificationReads=1;
        check(D::summarizeGuards(guardCase).verified,"completed W Guards did not permit verified summary");
        guardCase.weakpoint.multiplier.code=AttackPrediction::Code::Changed;
        check(D::summarizeGuards(guardCase).failed&&!D::summarizeGuards(guardCase).verified,"changed W identity treated as verified");
        D::configure(L"",false);
        const auto options=MoreCombatInfo::Configuration::load(ini.wstring());
        check(!options.diagnostics&&options.mode=="Detailed","configuration defaults/options changed");
        check(options.onlyInVats,"missing OnlyInVats key did not keep the VATS gate enabled");
        check(options.directory==L"diagnostics","missing Directory key did not use the Debug default");
        const auto packaged=MoreCombatInfo::Configuration::load(
            (root/"tools"/"more-combat-info"/"MoreCombatInfo.ini").wstring());
        check(packaged.directory==L"diagnostics","packaged Debug INI did not select diagnostics/");
        check(packaged.onlyInVats,"packaged Debug INI did not enable the VATS gate");
        const auto visibilityIni=std::filesystem::path(logDirectory)/"only-in-vats.ini";
        check(WritePrivateProfileStringW(L"Display",L"OnlyInVats",L"0",visibilityIni.c_str())!=FALSE,
            "OnlyInVats override INI write failed");
        check(!MoreCombatInfo::Configuration::load(visibilityIni.wstring()).onlyInVats,
            "OnlyInVats=0 did not restore the always-on HUD");
        const std::filesystem::path pathBase=L"C:\\lab\\game";
        const auto relative=MoreCombatInfo::configuredDiagnosticsDirectory(L"diagnostics",pathBase,L"");
        check(std::filesystem::path(relative)==pathBase/L"diagnostics",
            "relative diagnostics path not resolved beside INI");
        const auto absolute=MoreCombatInfo::configuredDiagnosticsDirectory(L"C:\\custom\\logs",pathBase,L"C:\\ignored\\local");
        check(std::filesystem::path(absolute)==std::filesystem::path(L"C:\\custom\\logs"),
            "absolute diagnostics path was rewritten");
        const std::filesystem::path localAppData=L"C:\\Users\\test\\AppData\\Local";
        const auto fallback=MoreCombatInfo::configuredDiagnosticsDirectory(L"",pathBase,localAppData.wstring());
        check(std::filesystem::path(fallback)==localAppData/L"MoreCombatInfo"/L"diagnostics",
            "empty Directory did not use LOCALAPPDATA");
        const auto noLocal=MoreCombatInfo::configuredDiagnosticsDirectory(L"",pathBase,L"");
        check(std::filesystem::path(noLocal)==pathBase/L"diagnostics",
            "empty Directory without LOCALAPPDATA did not fall back beside INI");
        check(D::configure(relative,true),"unified diagnostics directory setup failed");
        check(D::configuredDirectoryForTest()==relative,"main diagnostics directory differs from resolved path");
        AttackPrediction::configureGuardLog(relative);
        const auto guardPaths=AttackPrediction::guardLogPathsForTest();
        const auto guardRoot=std::filesystem::path(relative);
        auto guardPathMatches=[&](const std::wstring& value,const wchar_t* name){
            const std::filesystem::path path(value);
            return path.parent_path()==guardRoot&&path.filename().wstring().rfind(name,0)==0;
        };
        check(guardPathMatches(guardPaths.guards,L"guards-")&&guardPathMatches(guardPaths.ep167,L"ep167-")&&
              guardPathMatches(guardPaths.res01,L"res01-"),
            "Guard/EP167/RES01 logs did not share the diagnostics directory");
        D::configure(L"",false);
        check(MoreCombatInfo::Configuration::load(ini.wstring()).mode=="Detailed","configuration load keeps the INI value");
        D::configure((faultRoot/"concurrency").wstring(),true);
        HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,nullptr),release=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        std::thread holding([&]{D::testHoldLock(ready,release);});
        const bool acquired=WaitForSingleObject(ready,2000)==WAIT_OBJECT_0;
        const auto before=GetTickCount64();D::trace("test",4);const auto observed=D::status();const auto elapsed=GetTickCount64()-before;
        SetEvent(release);holding.join();CloseHandle(ready);CloseHandle(release);
        check(acquired&&elapsed<1000&&observed.dropped>0,"render-side diagnostics blocked on writer lock");
        D::configure(L"",false);
        {

            const auto toggleIni=std::filesystem::path(logDirectory)/"runtime-toggle.ini";
            {
                std::ofstream out(toggleIni,std::ios::binary|std::ios::trunc);
                out<<"[Product]\r\nEnabled=1\r\n[Diagnostics]\r\nEnabled=1\r\nDirectory=diag-sub\r\n";
            }
            LabUi::State toggleState;
            check(LabRuntime::Frontend::configure(toggleIni.wstring(),toggleState),
                "Frontend configure with Product/Diagnostics enabled");
            check(!AttackPrediction::guardLogPathsForTest().guards.empty()&&toggleState.diagnosticsEnabled,
                "Guard log paths configured when Diagnostics=1");
            Sleep(1050);
            {
                const auto tmp=std::filesystem::path(logDirectory)/"runtime-toggle.tmp";
                std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
                out<<"[Product]\r\nEnabled=0\r\n[Diagnostics]\r\nEnabled=1\r\nDirectory=diag-sub\r\n";
                out.close();
                MoveFileExW(tmp.c_str(),toggleIni.c_str(),MOVEFILE_REPLACE_EXISTING);
            }
            LabRuntime::Frontend::beforeFrame(toggleState,true);
            check(AttackPrediction::guardLogPathsForTest().guards.empty()&&
                  AttackPrediction::guardLogPathsForTest().ep167.empty()&&
                  AttackPrediction::guardLogPathsForTest().res01.empty()&&
                  D::status().state==D::State::Disabled&&!toggleState.diagnosticsEnabled,
                "Product Enabled=0 disables diagnostics and clears Guard/EP167/RES01 log paths");
        }
        {

            static std::wstring switchedTo;
            switchedTo.clear();
            const auto deniedPrimary=faultRoot/"readonly-game"/"diagnostics";
            const auto localFallback=faultRoot/"localappdata"/"MoreCombatInfo"/"diagnostics";
            const auto computedFallback=MoreCombatInfo::fallbackDiagnosticsDirectory(
                L"diagnostics",faultRoot/"readonly-game",(faultRoot/"localappdata").wstring());
            check(std::filesystem::path(computedFallback)==localFallback,
                "default relative diagnostics computes LOCALAPPDATA fallback");
            check(MoreCombatInfo::fallbackDiagnosticsDirectory(
                L"custom-logs",faultRoot/"readonly-game",(faultRoot/"localappdata").wstring()).empty(),
                "explicit custom diagnostics directory does not silently redirect");
            check(D::configure(deniedPrimary.wstring(),true,64ull*1024*1024,localFallback.wstring(),
                [](const std::wstring& dir){switchedTo=dir;}),"configure with fallback succeeded");
            D::testFailAccessDenied(false);
            D::writeSnapshot(snapshot);
            check(D::status().state==D::State::Written&&D::configuredDirectoryForTest()==localFallback.wstring()&&
                  switchedTo==localFallback.wstring()&&!std::filesystem::exists(deniedPrimary)&&
                  std::filesystem::exists(localFallback),
                "ERROR_ACCESS_DENIED on default diagnostics automatically switches to LOCALAPPDATA");
            const auto doubleFailPrimary=faultRoot/"denied-both-primary";
            const auto doubleFailFallback=faultRoot/"denied-both-fallback";
            check(D::configure(doubleFailPrimary.wstring(),true,64ull*1024*1024,doubleFailFallback.wstring()),
                "configure double-failure fixture");
            D::testFailAccessDenied(true);
            D::writeSnapshot(snapshot);
            check(D::status().state==D::State::DirectoryFailed&&D::status().error==ERROR_ACCESS_DENIED&&
                  D::status().failures==1,"double access-denied failure recorded once");
            Sleep(1050);
            D::writeSnapshot(snapshot);
            check(D::status().failures==1&&!std::filesystem::exists(doubleFailPrimary)&&
                  !std::filesystem::exists(doubleFailFallback),
                "locked-out diagnostics stops per-second retries until INI changes");
            D::configure(L"",false);
        }
        {

            const auto utf8Ini=std::filesystem::path(logDirectory)/"utf8-nobom.ini";
            const std::wstring expectedNonAscii=L"Diag\u00E9\134Sub\u00FC";
            {
                std::ofstream out(utf8Ini,std::ios::binary|std::ios::trunc);
                out<<"[Display]\r\nMode=Detailed\r\nOnlyInVats=0\r\n"
                   <<"[HUD]\r\nPosition=2\r\nPage=3\r\nOffsetX=+12.5\r\nOffsetY=-3.25\r\n"
                   <<"[Diagnostics]\r\nEnabled=1\r\nDirectory=Diag\xC3\xA9\134Sub\xC3\xBC\r\n";
            }
            const auto utf8BomIni=std::filesystem::path(logDirectory)/"utf8-bom.ini";
            {
                std::ofstream out(utf8BomIni,std::ios::binary|std::ios::trunc);
                out<<"\xEF\xBB\xBF[Diagnostics]\r\nDirectory=\"Diag\xC3\xA9\134a b\"\r\n";
            }
            const char* appliedLocale=std::setlocale(LC_NUMERIC,"de-DE");
            if(!appliedLocale)appliedLocale=std::setlocale(LC_NUMERIC,"German_Germany.1252");
            MoreCombatInfo::Configuration::ReadOnlyIni parsedUtf8(utf8Ini.wstring());
            const auto& utf8Opts=parsedUtf8.poll(0);
            const auto bomOpts=MoreCombatInfo::Configuration::load(utf8BomIni.wstring());
            const auto localeModel=MoreCombatInfo::buildViewModel(snapshot,text,MoreCombatInfo::DisplayMode::Simple,attack.sampledAt+50);
            std::setlocale(LC_NUMERIC,"C");
            check(utf8Opts.display.directory==expectedNonAscii&&utf8Opts.position==2&&utf8Opts.page==3&&
                  std::fabs(utf8Opts.offsetX-12.5f)<1e-5f&&std::fabs(utf8Opts.offsetY+3.25f)<1e-5f,
                "UTF-8 no-BOM non-ASCII Directory and dot-decimal offsets parse under comma LC_NUMERIC");
            check(bomOpts.directory==L"Diag\u00E9\134a b",
                "UTF-8 BOM quoted non-ASCII Directory with spaces parses cleanly");
            const auto& localeRange=group(localeModel,"RangeRetention");
            check(localeRange.fields.size()==2&&localeRange.fields[0].value=="5.8 Range units"&&
                  localeRange.fields[1].value=="12.3%",
                "HUD float formatting stays dot-decimal under comma LC_NUMERIC");
        }
        std::cout<<"More Combat Info tests: "<<checks<<" checks, 0 failures\n";
        return 0;
    }catch(const std::exception& error){
        std::cerr<<"More Combat Info test failure: "<<error.what()<<'\n';
        return 1;
    }
}
