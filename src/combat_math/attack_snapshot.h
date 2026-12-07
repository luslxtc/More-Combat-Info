#pragma once
#include "range_damage.h"
#include <cstdint>
#include <array>
#include <memory>
#include <vector>
#include "damage_prediction.h"
#include "conditions.h"

namespace AttackPrediction {
enum class Code {
    Ready, Disabled, Starting, NoPlayer, NoTarget, Weapon, UnsupportedWeapon,
    Read, Changed, Av, Seed, Ep35, Ep167, Ap, TargetState, Part,
    WeaponFactor, SourceFactor, TargetFactor, Context, Budget, Version,
    Ep36, Ep94, DamageType,
    BaseDamage,
    Resistance, Penetration, Projectile, Immunity, Range, FinalDamage,
    SourceScale,
    Invalid
};
struct Value { float value=CombatMath::unknown; Code code=Code::Starting; };
enum Hypothesis : std::uint32_t { H01=1,H02=2,H03=4,H04=8,H05=16,H06=32 };
enum class Limit { None, Calls, Bytes, Guards, SingleRead };

struct AttackBreakdown {
    int weaponDiscriminator=-1;
    float additiveSeed=CombatMath::unknown,multiplicativeSeed=CombatMath::unknown;
    float additiveBeforeEp167=CombatMath::unknown,ep167Contribution=CombatMath::unknown;
    float firingBonus=CombatMath::unknown,apBonus=CombatMath::unknown;
    float powerBonus=CombatMath::unknown,proximityBonus=CombatMath::unknown;
    float receivedBonus=CombatMath::unknown,stateBonus=CombatMath::unknown;
    float partBonus=CombatMath::unknown,consecutiveBonus=CombatMath::unknown;
    float sourceScale=CombatMath::unknown,ep35=CombatMath::unknown;
    float weaponIndexFactor=CombatMath::unknown,weaponEffectFactor=CombatMath::unknown;
    float attackDamageMult=CombatMath::unknown,pvpFactor=CombatMath::unknown;
    float shotCountFactor=CombatMath::unknown,fsourceFactor=CombatMath::unknown;
    float targetFactor=CombatMath::unknown,sneakFactor=CombatMath::unknown;
    float criticalFactor=CombatMath::unknown,contextFactor=CombatMath::unknown;
};
struct UnknownCondition {std::uint32_t function=0,page=0,parameterId=0;};
struct GuardPhase {
    const char* phase=nullptr;
    const char* stage=nullptr;
    const char* origin=nullptr;
    std::uint32_t guards=0,duplicates=0;
};
struct GuardAv {
    std::uint32_t id=0,calls=0,inclusive=0,self=0,recursive=0,duplicates=0;
    const char* origin=nullptr;
    const char* stage=nullptr;
};
struct Diagnostics {
    Limit limit=Limit::None;
    const char* section="inputs";
    const char* failureSection=nullptr;

    const char* failureReason=nullptr;
    const char* avFailure=nullptr;
    const char* targetFailure=nullptr;
    const char* guardFailureOrigin=nullptr;
    std::uint64_t failureAddress=0;
    std::uint32_t failureBytes=0,win32=0,guards=0,avFailureId=0,cacheHits=0,plainTotals=0,encodedModifiers=0;
    std::uint32_t guardFailureOffset=0,guardFailureSampleBytes=0,volatileReads=0;
    std::array<unsigned char,16> guardFailureExpected{},guardFailureActual{};
    std::uint32_t epStartReads=0,verificationReads=0,knownConditions=0,unknownCount=0;
    std::array<UnknownCondition,8> unknownConditions{};
    float apAv=CombatMath::unknown,apCoefficient=CombatMath::unknown,apBonus=CombatMath::unknown;
    float sneakBase=CombatMath::unknown,criticalBase=CombatMath::unknown,criticalAmplitude=CombatMath::unknown;
    std::array<float,6> stateAvs{CombatMath::unknown,CombatMath::unknown,CombatMath::unknown,CombatMath::unknown,CombatMath::unknown,CombatMath::unknown};
    std::array<float,6> stateContributions{CombatMath::unknown,CombatMath::unknown,CombatMath::unknown,CombatMath::unknown,CombatMath::unknown,CombatMath::unknown};
    std::uint32_t crippledParts=0xFFFFFFFF,activeEffects=0;
    std::uint32_t duplicateGuards=0,uniqueGuards=0,guardRequests=0,topAvCount=0,guardPhaseCount=0,otherPhaseGuards=0;
    std::uint32_t providerCacheHits=0,providerCacheMisses=0,providerCacheInvalidations=0,dataChanges=0;
    const char* guardFailureStage=nullptr;
    std::uint32_t guardFailureAvId=0;
    std::array<GuardAv,5> topAvs{};
    std::array<GuardPhase,32> guardPhases{};
    std::array<char,1024> guardLogPath{};
    std::uint32_t guardLogError=0;
    bool guardLogWritten=false;
    std::uint32_t ep167LogError=0;
    bool ep167LogWritten=false;
    std::uint32_t res01LogError=0;
    bool res01LogWritten=false;
};
enum class AvObservation { NotRead, NotCandidate, ReadZero, AssumedZeroUnavailable, ReadNonzero };
struct CategoryAv {std::uint32_t id=0;float value=CombatMath::unknown;AvObservation state=AvObservation::NotRead;};
struct Estimate {
    Value additive{},multiplicative{},mSeed{},sourceScale{};
    AttackBreakdown breakdown{};
    CombatMath::Truth sourceScaleCondition=CombatMath::Truth::Unknown;
    int sourceScaleSelector=-1;
    std::uint64_t weapon=0,instance=0;
    std::uint32_t weaponId=0,targetId=0;

    float knownPrefix=CombatMath::unknown,knownEpAddition=CombatMath::unknown;
    std::uint64_t issues=0;
    std::uint32_t assumptions=0,knownTerms=0,part=0xFFFFFFFF;
    std::array<CategoryAv,16> categories{};
    std::uint32_t reads=0,bytes=0;
    Diagnostics diagnostics{};
};
struct Weakpoint {
    Value multiplier{};
    float raw=CombatMath::unknown;
    float afterEp204=CombatMath::unknown,afterEp196=CombatMath::unknown;
    std::uint64_t weapon=0,instance=0;
    std::uint32_t weaponId=0,targetId=0;
    std::uint32_t part=0xFFFFFFFF;
    int disabled=-1;
    const char* detail="Waiting for selected VATS part";
    std::uint32_t reads=0,bytes=0;
    Diagnostics diagnostics{};
};
enum class ResistanceKind {
    Bypass, Physical, Fire, Frost, Energy, Electric,
    RadiationIngestion, RadiationExposure, Poison, Percentage
};
enum class ResistanceObservation { NotRead, Ready, Zero, Unknown, Error, NotApplicable };
enum class ResistanceStage {
    Applicability, TypeResistanceAv, AvifIdentity, Family, ArmorMode, ArmorParameters,
    GateResistanceLevel, NormalizedLevel, PrimaryTemplate, SecondaryTemplate,
    MatchingEffects, EquipmentContribution, SourceScale, TargetAvFallback,
    BeforeEp37, Ep37Candidates, Ep37Fold, ArmorRetention
};
struct ResistanceStep {
    ResistanceStage stage=ResistanceStage::Applicability;
    ResistanceObservation state=ResistanceObservation::NotRead;
    Code code=Code::Starting;
    float value=CombatMath::unknown;
    std::array<char,96> reason{};
};
struct ResistanceEffectIdentity {
    std::uint64_t effect=0,effectVtable=0,item=0,magic=0,magicVtable=0;
    std::uint32_t formId=0;
    std::uint8_t formType=0,expectedFormType=0;
    bool primary=false,secondary=false,captured=false;
};
struct ResistanceEquipmentItemTrace {
    std::uint64_t item=0,base=0,instance=0,data=0,curve=0;
    std::uint32_t formId=0,visitMask=0,rowCount=0,matchingRows=0;
    std::uint8_t formType=0;
    float condition=-1.0f,conditionBonus=0;
    float rawValue=0,effectiveValue=0,scaledValue=0,roundedValue=0;
    bool broken=false,duplicate=false,selected=false,curveUsed=false;
};
struct ResistanceEquipmentTrace {
    std::uint64_t inventory=0,inventoryVtable=0;
    std::uint64_t begin=0,end=0,capacity=0;
    std::uint64_t bypassKeyword=0,aliasManager=0,aliasMapBuckets=0,aliasMapCapacity=0,aliasMapHash=0;
    std::uint64_t keywordList=0,targetScaleAvif=0;
    std::uint32_t observed=0,selected=0,keywordListCount=0,ep85Candidates=0;
    std::uint32_t aliasMapFormId=0,aliasMapStart=0,aliasMapVisited=0;
    std::uint8_t itemCount=0,bypass=0;
    std::uint8_t aliasMapResult=0;
    float targetScale=1;
    bool captured=false,empty=false,targetScaleDefaulted=false,itemsTruncated=false;
    std::array<ResistanceEquipmentItemTrace,8> items{};
};
struct ResistanceEp37ConditionTrace {
    std::uint64_t node=0,parameter=0;
    std::uint32_t parameterId=0,page=0,function=0;
    std::uint8_t flags=0,runOn=0;
    CombatMath::Truth result=CombatMath::Truth::Unknown;
    Code code=Code::Starting;
    std::array<char,64> reason{};
};
struct ResistanceEp37CandidateTrace {
    std::uint64_t entry=0,owner=0,functionData=0,contextPages=0,curve=0;
    std::uint32_t ownerId=0,operation=0,contextCount=0,conditionCount=0;
    std::uint8_t flags=0;
    CombatMath::Condition condition=CombatMath::Condition::Unknown;
    float storedScalar=CombatMath::unknown,evaluatedValue=CombatMath::unknown;
    float actorValue=CombatMath::unknown;
    bool actorValuePresent=false,curveEvaluated=false;
    Code code=Code::Starting;
    std::array<char,64> reason{};
    std::array<ResistanceEp37ConditionTrace,8> conditions{};
};
struct ResistanceEp37Trace {
    std::uint32_t advertised=0,visited=0,matched=0,rejected=0,unknown=0;
    float seed=CombatMath::unknown,result=CombatMath::unknown;
    CombatMath::Error foldError=CombatMath::Error::InvalidInput;
    bool captured=false,complete=false,foldCaptured=false,truncated=false;
    Code code=Code::Starting;
    std::array<char,96> reason{};
    std::array<ResistanceEp37CandidateTrace,8> candidates{};
};
struct ResistanceEp94ConditionTrace {
    std::uint64_t node=0,parameter=0,context=0;
    std::uint32_t parameterId=0,contextId=0,page=0,function=0;
    std::uint8_t flags=0,runOn=0,operatorCode=0,contextKind=0,contextFormType=0,parameterFormType=0;
    float observed=CombatMath::unknown,comparison=CombatMath::unknown;
    CombatMath::Truth result=CombatMath::Truth::Unknown;
    Code code=Code::Starting;
    std::array<char,128> reason{};
};
struct ResistanceEp94CandidateTrace {
    std::uint64_t entry=0,owner=0,functionData=0,contextPages=0,curve=0,avif=0;
    std::uint32_t ownerId=0,operation=0,contextCount=0,conditionCount=0;
    std::uint8_t flags=0;
    CombatMath::Condition condition=CombatMath::Condition::Unknown;
    float storedScalar=CombatMath::unknown,evaluatedValue=CombatMath::unknown;
    float actorValue=CombatMath::unknown,curveInput=CombatMath::unknown;
    float foldedValue=CombatMath::unknown;
    bool actorValuePresent=false,curveEvaluated=false,curveFallback=false,reached=false;
    Code code=Code::Starting;
    std::array<char,128> reason{};
    std::array<ResistanceEp94ConditionTrace,8> conditions{};
};
struct ResistanceEp94Trace {
    std::uint32_t typeId=0,advertised=0,visited=0,matched=0,rejected=0,unknown=0;
    float seed=CombatMath::unknown,result=CombatMath::unknown;
    CombatMath::Error foldError=CombatMath::Error::InvalidInput;
    bool captured=false,complete=false,foldCaptured=false,truncated=false;
    Code code=Code::Starting;
    std::array<char,128> reason{};
    std::vector<ResistanceEp94CandidateTrace> candidates{};
};
struct ResistanceTrace {
    std::uint8_t count=0;
    std::array<ResistanceStep,18> steps{};
    ResistanceEffectIdentity matchingEffect{};
    ResistanceEquipmentTrace equipment{};
    ResistanceEp94Trace ep94{};
};
struct ResistanceTypeTrace {
    std::uint32_t typeId=0;
    ResistanceTrace trace{};
};
struct ResistanceTraceSet {
    std::uint32_t count=0;
    std::array<ResistanceTypeTrace,65> types{};
};
enum class DamageInputState { Ready, Estimate, Unknown };
struct ResistanceInput {
    std::uint64_t avif=0;
    ResistanceKind kind=ResistanceKind::Percentage;
    DamageInputState state=DamageInputState::Unknown;
    Code code=Code::Starting;

    bool applicable=true;
    CombatMath::Truth normalizedGate=CombatMath::Truth::Unknown;
    float beforeEp37=CombatMath::unknown,afterEp37=CombatMath::unknown,sourceScale=CombatMath::unknown;
    float normalizedBlend=CombatMath::unknown,normalizedSourceLevel=CombatMath::unknown;
    float normalizedTargetLevel=CombatMath::unknown,normalizedLevel=CombatMath::unknown;
    float normalizedMinimum=CombatMath::unknown,normalizedMaximum=CombatMath::unknown;
    CombatMath::ArmorMode mode=CombatMath::ArmorMode::Percentage;
    CombatMath::ArmorParameters parameters{};
    bool powerFamily=false,ep37Applied=false;
};
struct IncomingType {
    std::uint32_t id=0;
    Code code=Code::Starting;
    CombatMath::DamageChannel channel{};
    ResistanceInput resistance{};
    bool resistanceBypass=false;
};
enum class ActorValueInputState { NotRead, NoAvif, ReadZero, ReadNonzero, Unavailable };
struct DamageInputValue {
    float value=CombatMath::unknown;
    DamageInputState state=DamageInputState::Unknown;
    Code code=Code::Starting;
    ActorValueInputState observation=ActorValueInputState::NotRead;
    bool curveUsed=false,curveFallback=false;
};
struct DamageTypeInput {
    std::uint32_t id=0;
    std::uint64_t type=0,curve=0;
    std::uint64_t rawAmount=0;
    std::uint32_t rowCount=0;
    float rowBase=CombatMath::unknown,injectedBase=0,base=CombatMath::unknown;
    DamageInputValue q{};
    Code baseCode=Code::Starting;
    DamageInputState state=DamageInputState::Unknown;
    bool rowReady=false,injectionReady=true,defaultSharesType=false;
};
struct UnarmedInjectionInput {
    std::uint32_t typeId=0;
    std::uint64_t avif=0,type=0;
    float amount=CombatMath::unknown;
    ActorValueInputState observation=ActorValueInputState::NotRead;
    Code code=Code::Starting;
};
struct BaseDamageInputs {
    std::uint64_t weapon=0,instance=0,defaultType=0,weaponCurve=0;
    std::uint32_t weaponId=0,defaultTypeId=0,rows=0,injectedChannels=0,count=0;
    std::uint16_t defaultRaw=0,weaponLevelFloor=0,instanceLevel=0,defaultLevel=0,typeLevel=0;
    DamageInputValue defaultBase{},defaultQ{};
    std::array<DamageTypeInput,68> types{};
    std::array<UnarmedInjectionInput,4> injection{};
    CombatMath::Truth unarmedGate=CombatMath::Truth::Unknown;
    Code gateCode=Code::Starting;
    DamageInputState state=DamageInputState::Unknown;
    bool instanceLevelReady=false,defaultLevelReady=false,typeLevelReady=false;

    bool currentEquippedEstimate=true,actualHit=false;
};

struct Ep36Candidate {
    std::uint32_t ordinal=0,perk=0,effect=0xFFFFFFFF;
    const char* policy="unresolved identity";
    const char* reason="EP36 identity not resolved";
    CombatMath::Truth condition=CombatMath::Truth::Unknown;
};
struct Ep36Trace {
    std::array<Ep36Candidate,64> candidates{};
    std::uint32_t count=0,excluded=0,preserved=0;
    bool complete=false,verified=false,confirmedImmunity=false,unresolvedImmunity=false;
};
struct Incoming {
    std::uint64_t module=0,player=0,target=0,weapon=0,instance=0;
    std::uint32_t targetId=0;
    Value multiplier{};
    Ep36Trace ep36{};
    Code typesCode=Code::Starting,resistanceCode=Code::Starting;
    Code resistancePrimaryCode=Code::Ready;
    ResistanceObservation resistancePrimaryState=ResistanceObservation::NotRead;
    ResistanceStage resistancePrimaryStage=ResistanceStage::Applicability;
    std::uint32_t resistancePrimaryType=0;
    std::array<char,128> resistancePrimaryReason{};
    std::shared_ptr<ResistanceTraceSet> resistanceTrace{};
    ResistanceEp37Trace ep37{};
    std::array<IncomingType,65> types{};
    BaseDamageInputs damage{};
    std::uint32_t count=0,resistanceReady=0,resistanceBypassed=0,resistanceNotRequired=0,reads=0,bytes=0;
    Diagnostics diagnostics{};
};
struct FullDamageBucket {
    std::uint32_t typeId=0;
    Code code=Code::Starting;
    float damage=CombatMath::unknown;
    float resistanceBeforeEp37=CombatMath::unknown,resistanceAfterEp37=CombatMath::unknown;
    float armorRetention=CombatMath::unknown,afterArmor=CombatMath::unknown;
    float postIncoming=CombatMath::unknown,perProjectile=CombatMath::unknown;
    bool physicalMerged=false,bypassedArmor=false,nonHealth=false;
};
struct FullDamage {
    CombatMath::PredictionStatus status=CombatMath::PredictionStatus::Unknown;
    Code blocker=Code::Starting;
    std::uint64_t blockers=0;
    float beforeArmor=CombatMath::unknown,afterArmor=CombatMath::unknown;
    float postIncoming=CombatMath::unknown,perProjectile=CombatMath::unknown;
    float allProjectiles=CombatMath::unknown,armorRetention=CombatMath::unknown;
    float rangeRetention=CombatMath::unknown;
    std::uint32_t projectiles=0,count=0;
    bool beforeArmorReady=false,afterArmorReady=false,postIncomingReady=false;
    bool projectileReady=false,estimated=false;
    bool estimatedCurrentEquipped=false,estimatedSelectedPart=false;
    bool estimatedImmunity=false,containsNonHealth=false,physicalMerged=false,partial=false;
    std::array<FullDamageBucket,64> buckets{};
};
struct Snapshot {
    Value additive{},multiplicative{};
    AttackBreakdown breakdown{};
    Value mSeed{},sourceScale{};
    CombatMath::Truth sourceScaleCondition=CombatMath::Truth::Unknown;
    int sourceScaleSelector=-1;
    Estimate estimate{};
    Weakpoint weakpoint{};
    Incoming incoming{};
    FullDamage fullDamage{};
    Diagnostics diagnostics{};
    std::uint32_t playerId=0;
    std::uint64_t sampleStartedAt=0;
    std::uint32_t sampleDurationMs=0;
    struct ImageValidation {
        bool verified=false;
        std::uint32_t error=0;
        std::uint64_t module=0,imageSize=0;
    } image{};
    std::uint32_t weaponId=0,targetId=0,reads=0,bytes=0,error=0;
    std::uint64_t sampledAt=0;
};
}
