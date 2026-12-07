#define NOMINMAX
#include "diagnostics.h"
#include "../product.h"
#include "../ui_model.h"
#include "../../charge_time/attack_prediction.h"
#include "../../runtime/sync.h"
#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <mutex>
#include <sstream>
#include <atomic>
#include <new>

namespace MoreCombatInfo::Diagnostics {
namespace {
struct Log {
    LabSync::Mutex mutex;
    std::wstring path;
    std::uint64_t bytes=0,lastWrite=0;
    bool enabled=false;
    bool tainted=false;
    bool lockedOut=false;
    std::wstring directory,fallbackDirectory,tracePath;
    void (*onDirectoryChanged)(const std::wstring&)=nullptr;
    std::string pendingTrace;bool truncateTrace=false;
    std::uint64_t capacity=64ull*1024*1024,traceBytes=0;
    std::atomic<std::uint64_t> condition{0},publishedBytes{0},dropped{0};
    std::atomic<std::uint64_t> lastFailure{0},failures{0};
};
Log& log() {

    alignas(Log) static unsigned char storage[sizeof(Log)];
    static auto* value=new (storage) Log;
    return *value;
}
void condition(State stage,unsigned error=0) noexcept {
    const auto value=(static_cast<std::uint64_t>(error)<<32)|static_cast<unsigned>(stage);
    if(stage>=State::DirectoryFailed){log().lastFailure=value;++log().failures;}
    log().condition.store(value);
}
#ifdef MORE_DIAGNOSTICS_TEST
std::atomic<unsigned> writeFault{0};
std::atomic<unsigned> accessFault{0};
#endif
bool isTransientOpenError(unsigned err) noexcept {
    return err==ERROR_SHARING_VIOLATION||err==ERROR_LOCK_VIOLATION;
}
void assignLogPaths(Log& state,const std::wstring& dir) {
    const auto stamp=std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    state.directory=dir;
    state.path=(std::filesystem::path(dir)/(L"more-combat-info-"+stamp+L".jsonl")).wstring();
    state.tracePath=(std::filesystem::path(dir)/(L"overlay-"+stamp+L".log")).wstring();
}
std::string jsonText(const std::string& value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << '"';
    for(unsigned char c:value){
        switch(c){
        case '"':out<<"\\\"";break;
        case '\\':out<<"\\\\";break;
        case '\b':out<<"\\b";break;
        case '\f':out<<"\\f";break;
        case '\n':out<<"\\n";break;
        case '\r':out<<"\\r";break;
        case '\t':out<<"\\t";break;
        default:
            if(c<0x20)out<<"\\u"<<std::hex<<std::setw(4)<<std::setfill('0')<<static_cast<unsigned>(c)<<std::dec;
            else out<<static_cast<char>(c);
        }
    }
    out << '"';
    return out.str();
}
std::string jsonFloat(float value) {
    if(!std::isfinite(value))return "null";
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9) << value;
    return out.str();
}
std::string jsonId(std::uint32_t value) {
    char buf[16]{};
    std::snprintf(buf,sizeof(buf),"\"%08X\"",value);
    return buf;
}
std::string jsonAddress(std::uint64_t value) {
    if(!value)return jsonText("");
    char buf[32]{};
    std::snprintf(buf,sizeof(buf),"\"0x%llX\"",static_cast<unsigned long long>(value));
    return buf;
}
std::string codeText(AttackPrediction::Code value) {
    return AttackPrediction::code(value);
}
const AttackPrediction::ResistanceStep* step(const AttackPrediction::ResistanceTrace& trace,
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
void resistanceValues(std::ostringstream& out,const AttackPrediction::ResistanceTrace* trace) {
    if(!trace)return;
    const std::array<AttackPrediction::ResistanceStage,7> stages{{
        AttackPrediction::ResistanceStage::PrimaryTemplate,
        AttackPrediction::ResistanceStage::SecondaryTemplate,
        AttackPrediction::ResistanceStage::MatchingEffects,
        AttackPrediction::ResistanceStage::EquipmentContribution,
        AttackPrediction::ResistanceStage::SourceScale,
        AttackPrediction::ResistanceStage::BeforeEp37,
        AttackPrediction::ResistanceStage::Ep37Fold
    }};
    const std::array<const char*,7> names{{
        "primary_template","secondary_template","matching_effects","equipment",
        "source_scale","before_ep37","after_ep37"
    }};
    bool first=true;
    for(std::size_t i=0;i<stages.size();++i){
        const auto* value=step(*trace,stages[i]);
        if(!value)continue;
        if(!first)out<<',';
        first=false;
        out<<"{\"stage\":"<<jsonText(names[i])<<",\"value\":"<<jsonFloat(value->value)
           <<",\"state\":"<<jsonText(AttackPrediction::resistanceObservationName(value->state))
           <<",\"code\":"<<jsonText(codeText(value->code))<<'}';
    }
}
void addError(std::ostringstream& out,bool& first,const char* parameter,
              AttackPrediction::Code value,const char* detail=nullptr) {
    if(value==AttackPrediction::Code::Ready&&!detail)return;
    if(!first)out<<',';
    first=false;
    out<<"{\"parameter\":"<<jsonText(parameter)<<",\"code\":"<<jsonText(codeText(value))
       <<",\"reason\":"<<jsonText(detail?detail:AttackPrediction::reason(value))<<'}';
}
void contribution(std::ostringstream& out,bool& first,const char* id,float value) {
    if(!first)out<<',';
    first=false;
    out<<"{\"id\":"<<jsonText(id)<<",\"value\":"<<jsonFloat(value)<<'}';
}
}

bool configure(const std::wstring& directory,bool enabled,std::uint64_t capacity,
               const std::wstring& fallbackDirectory,
               void (*onDirectoryChanged)(const std::wstring&)) noexcept {
    try {
        auto& state=log();
        std::lock_guard<LabSync::Mutex> lock(state.mutex);
        state.enabled=enabled;state.path.clear();state.tracePath.clear();state.bytes=0;state.lastWrite=0;
        state.pendingTrace.clear();state.truncateTrace=false;state.traceBytes=0;state.directory=directory;
        state.fallbackDirectory=fallbackDirectory;state.onDirectoryChanged=onDirectoryChanged;
        state.capacity=capacity;state.tainted=false;state.lockedOut=false;
        state.publishedBytes=0;state.dropped=0;state.lastFailure=0;state.failures=0;condition(enabled?State::Ready:State::Disabled);
        if(!enabled)return true;
        if(directory.empty()){state.lockedOut=true;condition(State::DirectoryFailed,ERROR_PATH_NOT_FOUND);return false;}
        assignLogPaths(state,directory);
        return !state.path.empty();
    }catch(const std::bad_alloc&){
        condition(State::InternalError,ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }catch(...){
        condition(State::InternalError);return false;
    }
}

void writeSnapshot(const Distance::Snapshot& snapshot,const PollStats& stats) noexcept {
    try {
        auto& state=log();
        std::lock_guard<LabSync::Mutex> lock(state.mutex);
        if(!state.enabled||state.path.empty()||state.tainted||state.lockedOut)return;
        const auto now=GetTickCount64();
        if(state.lastWrite&&now-state.lastWrite<1000)return;
        if(state.bytes>=state.capacity||state.capacity-state.bytes<128){condition(State::Capacity);return;}
        state.lastWrite=now;

        auto openDestination=[&](State& failureStage,unsigned& failureCode)->HANDLE{
#ifdef MORE_DIAGNOSTICS_TEST
            const auto injected=accessFault.load();
            if(injected){
                accessFault.store(injected==2u?1u:0u);
                failureStage=State::DirectoryFailed;
                failureCode=ERROR_ACCESS_DENIED;
                return INVALID_HANDLE_VALUE;
            }
#endif
            std::error_code dirErr;
            std::filesystem::create_directories(state.directory,dirErr);
            if(dirErr){
                failureStage=State::DirectoryFailed;
                failureCode=static_cast<unsigned>(dirErr.value());
                return INVALID_HANDLE_VALUE;
            }
            const HANDLE handle=CreateFileW(state.path.c_str(),FILE_APPEND_DATA,
                FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(handle==INVALID_HANDLE_VALUE){
                failureStage=State::OpenFailed;
                failureCode=GetLastError();
            }
            return handle;
        };
        State openStage=State::Ready;
        unsigned openError=0;
        HANDLE file=openDestination(openStage,openError);
        if(file==INVALID_HANDLE_VALUE&&openError==ERROR_ACCESS_DENIED&&!state.fallbackDirectory.empty()){
            const auto nextDir=std::move(state.fallbackDirectory);
            state.fallbackDirectory.clear();
            assignLogPaths(state,nextDir);
            if(state.onDirectoryChanged)state.onDirectoryChanged(state.directory);
            openStage=State::Ready;openError=0;
            file=openDestination(openStage,openError);
        }
        if(file==INVALID_HANDLE_VALUE){
            if(openStage==State::DirectoryFailed||!isTransientOpenError(openError))
                state.lockedOut=true;
            condition(openStage,openError);
            return;
        }
        struct HandleGuard {
            HANDLE h;
            ~HandleGuard(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
        } fileGuard{file};

        const auto& attack=snapshot.attack;
        const auto& incoming=attack.incoming;
        const auto& full=attack.fullDamage;
        const bool strictA=attack.additive.code==AttackPrediction::Code::Ready;
        const bool strictM=attack.multiplicative.code==AttackPrediction::Code::Ready;
        const auto& aBreakdown=strictA?attack.breakdown:attack.estimate.breakdown;
        const auto& mBreakdown=strictM?attack.breakdown:attack.estimate.breakdown;

        std::ostringstream out;
        out.imbue(std::locale::classic());
        out<<std::setprecision(9);
        SYSTEMTIME utc{};GetSystemTime(&utc);char stamp[40]{};
        std::snprintf(stamp,sizeof(stamp),"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
            utc.wYear,utc.wMonth,utc.wDay,utc.wHour,utc.wMinute,utc.wSecond,utc.wMilliseconds);
        const auto health=status();
        out<<"{\"diagnostic_status\":{\"state\":"<<jsonText(stateName(health.state))<<",\"error\":"<<health.error
           <<",\"last_failure_state\":"<<jsonText(health.failures?stateName(static_cast<State>(static_cast<unsigned>(health.lastFailure))):"None")
           <<",\"last_failure_error\":"<<(health.lastFailure>>32)<<",\"failures\":"<<health.failures<<",\"dropped_trace_events\":"<<health.dropped<<"},\"schema\":2,\"event\":\"more_combat_snapshot\",\"utc\":"<<jsonText(stamp)<<",\"tick_ms\":"<<now
           <<",\"pid\":"<<GetCurrentProcessId()<<',';
        const bool identityValid=snapshot.locked.identityValid;
        out<<"\"player_target_weapon\":{\"player\":"<<jsonId(attack.playerId)
           <<",\"target\":"<<(identityValid?jsonId(snapshot.locked.formId):std::string("null"))
           <<",\"identity_valid\":"<<(identityValid?"true":"false")
           <<",\"weapon\":"<<jsonId(attack.weaponId?attack.weaponId:attack.estimate.weaponId)
           <<",\"weapon_instance\":"<<jsonAddress(incoming.damage.instance)<<"},";
        out<<"\"selected_body_part\":{\"canonical\":"<<
            (attack.weakpoint.part==0xFFFFFFFF?"null":std::to_string(attack.weakpoint.part))
           <<",\"vats_index\":"<<snapshot.locked.selectionIndex
           <<",\"vats_slot\":"<<snapshot.locked.selectionSlot<<"},";
        out<<"\"weapon_discriminator\":"<<
            (mBreakdown.weaponDiscriminator<0?"null":std::to_string(mBreakdown.weaponDiscriminator))<<',';
        out<<"\"attack_context\":{\"scenario\":\"ordinary_ranged_direct\","
             "\"explosive\":false,\"bash\":false,\"sneak\":\"excluded\","
             "\"critical\":\"excluded\",\"actual_hit\":false,\"assumptions\":[";
        bool firstAssumption=true;
        for(const auto& item:std::array<std::pair<unsigned,const char*>,6>{{{1,"H01"},{2,"H02"},{4,"H03"},{8,"H04"},{16,"H05"},{32,"H06"}}}){
            if(!(attack.estimate.assumptions&item.first))continue;
            if(!firstAssumption)out<<',';
            firstAssumption=false;out<<jsonText(item.second);
        }
        out<<"]},";
        out<<"\"projectile_count\":"<<(full.projectiles?std::to_string(full.projectiles):"null")<<',';
        out<<"\"strict_a_m\":{\"a\":"<<jsonFloat(attack.additive.value)
           <<",\"a_code\":"<<jsonText(codeText(attack.additive.code))
           <<",\"m\":"<<jsonFloat(attack.multiplicative.value)
           <<",\"m_code\":"<<jsonText(codeText(attack.multiplicative.code))<<"},";
        out<<"\"seeds\":{\"strict\":{\"a\":"<<jsonFloat(attack.breakdown.additiveSeed)
           <<",\"m\":"<<jsonFloat(attack.breakdown.multiplicativeSeed)
           <<"},\"estimate\":{\"a\":"<<jsonFloat(attack.estimate.breakdown.additiveSeed)
           <<",\"m\":"<<jsonFloat(attack.estimate.breakdown.multiplicativeSeed)<<"}},";
        out<<"\"additive_contributions\":[";
        bool first=true;
        contribution(out,first,"seed",aBreakdown.additiveSeed);
        contribution(out,first,"firing_factor_minus_one",aBreakdown.firingBonus);
        contribution(out,first,"ap",aBreakdown.apBonus);
        contribution(out,first,"power",aBreakdown.powerBonus);
        contribution(out,first,"proximity",aBreakdown.proximityBonus);
        contribution(out,first,"received",aBreakdown.receivedBonus);
        contribution(out,first,"state",aBreakdown.stateBonus);
        contribution(out,first,"body_part",aBreakdown.partBonus);
        contribution(out,first,"consecutive",aBreakdown.consecutiveBonus);
        contribution(out,first,"ep167_fold",aBreakdown.ep167Contribution);
        out<<"],\"multiplicative_factors\":[";
        first=true;
        contribution(out,first,"seed",mBreakdown.multiplicativeSeed);
        contribution(out,first,"source_scale",mBreakdown.sourceScale);
        contribution(out,first,"ep35",mBreakdown.ep35);
        contribution(out,first,"weapon_index",mBreakdown.weaponIndexFactor);
        contribution(out,first,"weapon_effect",mBreakdown.weaponEffectFactor);
        contribution(out,first,"attack_damage",mBreakdown.attackDamageMult);
        contribution(out,first,"pvp",mBreakdown.pvpFactor);
        contribution(out,first,"shot_count",mBreakdown.shotCountFactor);
        contribution(out,first,"fsource",mBreakdown.fsourceFactor);
        contribution(out,first,"target",mBreakdown.targetFactor);
        contribution(out,first,"context",mBreakdown.contextFactor);
        contribution(out,first,"sneak",mBreakdown.sneakFactor);
        contribution(out,first,"critical",mBreakdown.criticalFactor);
        out<<"],\"body_part_modifiers\":{\"raw\":"<<jsonFloat(attack.weakpoint.raw)
           <<",\"after_ep204\":"<<jsonFloat(attack.weakpoint.afterEp204)
           <<",\"after_ep196\":"<<jsonFloat(attack.weakpoint.afterEp196)
           <<",\"final\":"<<jsonFloat(attack.weakpoint.multiplier.value)
           <<",\"code\":"<<jsonText(codeText(attack.weakpoint.multiplier.code))<<"},";
        out<<"\"ep36_policy\":{\"scope\":"<<jsonText(std::string("Steam ")+gameVersion)<<",\"complete\":"
           <<(incoming.ep36.complete?"true":"false")<<",\"verified\":"<<(incoming.ep36.verified?"true":"false")
           <<",\"excluded\":"<<incoming.ep36.excluded
           <<",\"preserved_conflicts\":"<<incoming.ep36.preserved
           <<",\"confirmed_immunity\":"<<(incoming.ep36.confirmedImmunity?"true":"false")
           <<",\"unresolved_immunity\":"<<(incoming.ep36.unresolvedImmunity?"true":"false")
           <<",\"candidates\":[";
        for(unsigned i=0;i<incoming.ep36.count;++i){
            const auto& row=incoming.ep36.candidates[i];if(i)out<<',';
            out<<"{\"ordinal\":"<<row.ordinal<<",\"perk\":"<<jsonId(row.perk)
               <<",\"effect_index\":"<<(row.effect==0xFFFFFFFF?"null":std::to_string(row.effect))
               <<",\"policy\":"<<jsonText(row.policy)<<",\"condition\":"<<static_cast<unsigned>(row.condition)
               <<",\"reason\":"<<jsonText(row.reason)<<'}';
        }
        out<<"]},";
        out<<"\"resistance_contributions\":[";
        bool firstResistance=true;
        for(unsigned i=0;i<incoming.count;++i){
            const auto& type=incoming.types[i];
            if(!firstResistance)out<<',';
            firstResistance=false;
            const auto* trace=resistanceTrace(snapshot,type.id);
            out<<"{\"type_id\":"<<jsonId(type.id)<<",\"applicable\":"
               <<(type.resistance.applicable?"true":"false")<<",\"bypass\":"
               <<(type.resistanceBypass?"true":"false")<<",\"before_ep37\":"
               <<jsonFloat(type.resistance.beforeEp37)<<",\"after_ep37\":"
               <<jsonFloat(type.resistance.afterEp37)<<",\"contributions\":[";
            resistanceValues(out,trace);out<<"]}";
        }
        out<<"],\"image_validation\":{\"game_version\":"<<jsonText(gameVersion)
           <<",\"expected_sha256\":"<<jsonText(expectedImageSha256)
           <<",\"verified\":"<<(attack.image.verified?"true":"false")
           <<",\"disk_hash_verified\":"<<(attack.image.verified?"true":"false")
           <<",\"live_marker_verified\":"<<(attack.image.verified?"true":"false")
           <<",\"module\":"<<jsonAddress(attack.image.module)
           <<",\"image_size\":"<<attack.image.imageSize
           <<",\"error\":"<<attack.image.error<<"},";
        const std::uint64_t reads=static_cast<std::uint64_t>(snapshot.readCalls)+attack.reads+
            attack.estimate.reads+attack.weakpoint.reads+incoming.reads+snapshot.retention.readCalls;
        const std::uint64_t bytes=static_cast<std::uint64_t>(snapshot.readBytes)+attack.bytes+
            attack.estimate.bytes+attack.weakpoint.bytes+incoming.bytes+snapshot.retention.readBytes;
        out<<"\"memory_reads\":{\"total\":"<<reads<<",\"bytes\":"<<bytes
           <<",\"distance\":{\"reads\":"<<snapshot.readCalls<<",\"bytes\":"<<snapshot.readBytes<<"}"
           <<",\"strict\":{\"reads\":"<<attack.reads<<",\"bytes\":"<<attack.bytes<<"}"
           <<",\"estimate\":{\"reads\":"<<attack.estimate.reads<<",\"bytes\":"<<attack.estimate.bytes<<"}"
           <<",\"body_part\":{\"reads\":"<<attack.weakpoint.reads<<",\"bytes\":"<<attack.weakpoint.bytes<<"}"
           <<",\"incoming\":{\"reads\":"<<incoming.reads<<",\"bytes\":"<<incoming.bytes<<"}"
           <<",\"range\":{\"reads\":"<<snapshot.retention.readCalls<<",\"bytes\":"<<snapshot.retention.readBytes<<"}},";
        const auto summary=summarizeGuards(attack);
        const auto kept=summary.kept,duplicates=summary.duplicates,changes=summary.changes;
        const bool guardFailure=summary.failed,verified=summary.verified;
        out<<"\"guards\":{\"count\":"<<kept<<",\"duplicates\":"<<duplicates
           <<",\"data_changes\":"<<changes<<",\"consistent\":"
           <<(guardFailure||changes?"false":(verified?"true":"null"))<<",\"passes\":[";
        const AttackPrediction::Diagnostics* guardPasses[]={&attack.diagnostics,&attack.estimate.diagnostics,&attack.weakpoint.diagnostics,&incoming.diagnostics};
        const char* passNames[]={"strict","estimate","weakpoint","incoming"};
        const bool identityFailed[]={attack.additive.code==AttackPrediction::Code::Changed||attack.multiplicative.code==AttackPrediction::Code::Changed,
            attack.estimate.additive.code==AttackPrediction::Code::Changed||attack.estimate.multiplicative.code==AttackPrediction::Code::Changed,
            attack.weakpoint.multiplier.code==AttackPrediction::Code::Changed,incoming.multiplier.code==AttackPrediction::Code::Changed};
        for(unsigned i=0;i<4;++i){
            if(i)out<<',';const auto& p=*guardPasses[i];
            const bool failed=p.guardFailureStage||p.dataChanges||identityFailed[i];
            const bool complete=p.verificationReads&&!p.failureSection&&!p.avFailure&&!p.targetFailure&&!failed;
            out<<"{\"pass\":"<<jsonText(passNames[i])<<",\"guards\":"<<(p.uniqueGuards?p.uniqueGuards:p.guards)
               <<",\"verification_reads\":"<<p.verificationReads<<",\"status\":"<<jsonText(failed?"failed":(complete?"verified":"not_completed"))<<'}';
        }
        out<<"]},";
        const auto age=attack.sampledAt&&now>=attack.sampledAt?now-attack.sampledAt:0;
        out<<"\"sampling\":{\"started_at\":"<<attack.sampleStartedAt
           <<",\"duration_ms\":"<<attack.sampleDurationMs
           <<",\"updated_at\":"<<attack.sampledAt<<",\"data_age_ms\":"<<age<<"},";

        auto histogram=[&](const char* label,const PollHistogram& value){
            out<<"\""<<label<<"\":{\"count\":"<<value.count<<",\"max_us\":"<<value.maxUs<<",\"buckets\":[";
            for(std::size_t i=0;i<value.buckets.size();++i){if(i)out<<',';out<<value.buckets[i];}
            out<<"]}";
        };
        out<<"\"poll_latency\":{\"connect_us\":"<<stats.connectUs
           <<",\"bucket_edges_us\":[100,250,500,1000,2000,5000,10000],";
        histogram("with_target",stats.withTarget);out<<',';
        histogram("without_target",stats.withoutTarget);out<<"},";

        const char* failureReason=attack.diagnostics.failureReason;
        if(!failureReason)failureReason=attack.estimate.diagnostics.failureReason;
        if(!failureReason)failureReason=attack.weakpoint.diagnostics.failureReason;
        if(!failureReason)failureReason=attack.incoming.diagnostics.failureReason;
        if(failureReason)out<<"\"failure_reason\":"<<jsonText(failureReason)<<',';
        out<<"\"errors\":[";
        bool firstError=true;
        addError(out,firstError,"final",full.blocker);
        addError(out,firstError,"strict_a",attack.additive.code);
        addError(out,firstError,"strict_m",attack.multiplicative.code);
        addError(out,firstError,"estimate_a",attack.estimate.additive.code);
        addError(out,firstError,"estimate_m",attack.estimate.multiplicative.code);
        addError(out,firstError,"m_seed",attack.estimate.mSeed.code);
        addError(out,firstError,"source_scale",attack.estimate.sourceScale.code);
        addError(out,firstError,"body_part",attack.weakpoint.multiplier.code);
        addError(out,firstError,"ep36",incoming.multiplier.code);
        addError(out,firstError,"ep94",incoming.typesCode);
        addError(out,firstError,"resistance",incoming.resistanceCode);
        if(incoming.resistancePrimaryReason[0])
            addError(out,firstError,"resistance_primary",incoming.resistancePrimaryCode,
                incoming.resistancePrimaryReason.data());
        for(unsigned i=0;i<incoming.count;++i)
            addError(out,firstError,"ep94_type",incoming.types[i].code);
        if(snapshot.retention.status!=DamageRetention::Status::Ready)
            addError(out,firstError,"range",AttackPrediction::Code::Range);
        if(attack.diagnostics.avFailure)
            addError(out,firstError,"actor_value",AttackPrediction::Code::Av,attack.diagnostics.avFailure);
        if(attack.diagnostics.targetFailure)
            addError(out,firstError,"target_state",AttackPrediction::Code::TargetState,attack.diagnostics.targetFailure);
        if(attack.estimate.diagnostics.avFailure)
            addError(out,firstError,"estimate_actor_value",AttackPrediction::Code::Av,attack.estimate.diagnostics.avFailure);
        if(attack.estimate.diagnostics.targetFailure)
            addError(out,firstError,"estimate_target_state",AttackPrediction::Code::TargetState,attack.estimate.diagnostics.targetFailure);
        if(incoming.diagnostics.guardFailureStage)
            addError(out,firstError,"guard_consistency",AttackPrediction::Code::Changed,
                incoming.diagnostics.guardFailureStage);
        if(attack.estimate.diagnostics.guardFailureStage)
            addError(out,firstError,"estimate_guard_consistency",AttackPrediction::Code::Changed,
                attack.estimate.diagnostics.guardFailureStage);
        if(attack.weakpoint.diagnostics.guardFailureStage)
            addError(out,firstError,"weakpoint_guard_consistency",AttackPrediction::Code::Changed,
                attack.weakpoint.diagnostics.guardFailureStage);
        out<<"],\"selected_passes\":{\"a\":"<<jsonText(strictA?"strict":"estimate")
           <<",\"m\":"<<jsonText(strictM?"strict":"estimate")<<"},\"display_groups\":[";

        static const TextCatalog english;
        const auto groups=buildViewModel(snapshot,english,DisplayMode::Diagnostic,now);
        bool firstGroup=true;
        for(const auto& group:groups){
            if(!firstGroup)out<<',';firstGroup=false;
            out<<"{\"id\":"<<jsonText(group.id)<<",\"fields\":[";bool firstField=true;
            for(const auto& field:group.fields){
                if(!firstField)out<<',';firstField=false;
                out<<"{\"name\":"<<jsonText(field.label)<<",\"value\":"<<jsonText(field.value)
                   <<",\"status\":"<<jsonText(field.badge)<<",\"code\":"<<jsonText(field.errorCode)<<'}';
            }
            out<<"]}";
        }
        out<<"]}\n";

        const auto line=out.str();
        if(line.size()>state.capacity-state.bytes){condition(State::Capacity);return;}
        DWORD written=0;
        BOOL ok=FALSE;unsigned error=0;
#ifdef MORE_DIAGNOSTICS_TEST
        const auto fault=writeFault.exchange(0);
        if(fault){written=fault==2?1u:0u;error=ERROR_WRITE_FAULT;}
        else
#endif
        {ok=WriteFile(file,line.data(),static_cast<DWORD>(line.size()),&written,nullptr);if(!ok)error=GetLastError();}
        state.bytes+=written;state.publishedBytes=state.bytes;
        fileGuard.h=INVALID_HANDLE_VALUE;
        CloseHandle(file);
        if(!ok||written!=line.size()){state.tainted=written!=0;condition(State::WriteFailed,error?error:ERROR_WRITE_FAULT);return;}
        condition(State::Written);
        if(!state.pendingTrace.empty()){
            const DWORD disposition=state.truncateTrace?CREATE_ALWAYS:OPEN_ALWAYS;
            const auto traceFile=CreateFileW(state.tracePath.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,disposition,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(traceFile==INVALID_HANDLE_VALUE){condition(State::OpenFailed,GetLastError());return;}
            state.truncateTrace=false;
            DWORD traceWritten=0;
            const auto n=static_cast<DWORD>(state.pendingTrace.size());
            const BOOL traceOk=WriteFile(traceFile,state.pendingTrace.data(),n,&traceWritten,nullptr);
            const auto traceError=traceOk?ERROR_WRITE_FAULT:GetLastError();CloseHandle(traceFile);
            state.traceBytes+=traceWritten;state.pendingTrace.clear();
            if(!traceOk||traceWritten!=n){state.tainted=traceWritten!=0;condition(State::WriteFailed,traceError);}
        }
    }catch(const std::bad_alloc&){
        condition(State::InternalError,ERROR_NOT_ENOUGH_MEMORY);
    }catch(...){
        condition(State::InternalError);
    }
}

Status status() noexcept {
    const auto packed=log().condition.load();
    return {static_cast<State>(static_cast<unsigned>(packed)),static_cast<unsigned>(packed>>32),log().publishedBytes.load(),log().dropped.load(),log().lastFailure.load(),log().failures.load()};
}
std::string warningText(const AttackPrediction::Snapshot& sample) {
    std::string result;
    auto add=[&](const char* name,unsigned error){if(!error)return;const auto item=std::string(name)+" [Win32 "+std::to_string(error)+"]";
        if(result.find(item)!=std::string::npos)return;if(!result.empty())result+="; ";result+=item;};
    const auto current=status();if(current.state>=State::DirectoryFailed){
        if(current.error)add(stateName(current.state),current.error);
        else{if(!result.empty())result+="; ";result+=stateName(current.state);}
    }
    const AttackPrediction::Diagnostics* passes[]={&sample.diagnostics,&sample.estimate.diagnostics,&sample.weakpoint.diagnostics,&sample.incoming.diagnostics};
    for(const auto* p:passes){add("Guard log failed",p->guardLogError);add("EP167 log failed",p->ep167LogError);add("Resistance log failed",p->res01LogError);}
    return result;
}
const char* stateName(State value) noexcept {
    switch(value){case State::Disabled:return "Disabled";case State::Ready:return "Pending";case State::Written:return "Written";
    case State::DirectoryFailed:return "Log directory failed";case State::OpenFailed:return "Log open failed";
    case State::WriteFailed:return "Log write failed";case State::Capacity:return "Log capacity reached";default:return "Diagnostics failed";}
}
void trace(const char* text,std::size_t size) noexcept {
    try{
        if(status().state==State::Disabled)return;
        auto& s=log();std::unique_lock<LabSync::Mutex> lock(s.mutex,std::try_to_lock);
        if(!lock.owns_lock()){++s.dropped;return;}
        if(!s.enabled||s.tainted||s.lockedOut||!text||size>65536){++s.dropped;return;}
        if(s.traceBytes+s.pendingTrace.size()+size>65536){s.pendingTrace.clear();s.traceBytes=0;s.truncateTrace=true;}
        s.pendingTrace.append(text,size);
    }catch(...){++log().dropped;}
}
#ifdef MORE_DIAGNOSTICS_TEST
void testFailWrite(bool partial) noexcept {writeFault=partial?2u:1u;}
void testFailAccessDenied(bool failFallbackToo) noexcept {accessFault=failFallbackToo?2u:1u;}
void testHoldLock(void* ready,void* release) noexcept {
    std::lock_guard<LabSync::Mutex> lock(log().mutex);SetEvent(ready);WaitForSingleObject(release,2000);
}
std::wstring configuredDirectoryForTest() noexcept {
    auto& state=log();std::lock_guard<LabSync::Mutex> lock(state.mutex);
    return state.directory;
}
#endif
}
