#include "attack_trace.h"
#include "../generated/runtime_rvas.generated.h"
#include <filesystem>
#include <locale>
#include <sstream>

namespace AttackPrediction {
namespace detail {
GuardLog& guardLog(){static auto* value=new GuardLog;return *value;}
bool resistanceLogEnabled() noexcept {
    return guardLog().resistanceLogging.load(std::memory_order_relaxed);
}
namespace {
bool isTransientSharingError(unsigned err) noexcept {
    return err==ERROR_SHARING_VIOLATION||err==ERROR_LOCK_VIOLATION;
}
void applyGuardPaths(GuardLog& log,const std::wstring& directory) {
    const auto base=std::filesystem::path(directory);
    const auto suffix=std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    log.path=(base/(L"guards-"+suffix+L".jsonl")).wstring();
    log.epPath=(base/(L"ep167-"+suffix+L".jsonl")).wstring();
    log.resPath=(base/(L"res01-"+suffix+L".jsonl")).wstring();
}

unsigned appendTraceLine(GuardLog& log,std::wstring GuardLog::* targetPath,std::uint64_t& bytes,const std::string& text) {
    constexpr std::uint64_t limit=32ULL*1024*1024;
    if(log.lockedOut)return log.error?log.error:ERROR_ACCESS_DENIED;
    if(bytes>=limit||text.size()>limit-bytes)return ERROR_FILE_TOO_LARGE;
    auto tryWrite=[&](const std::wstring& path)->unsigned{
        std::error_code error;std::filesystem::create_directories(std::filesystem::path(path).parent_path(),error);
        if(error)return static_cast<unsigned>(error.value());
        const HANDLE file=CreateFileW(path.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)return GetLastError();
        DWORD written=0;const bool ok=WriteFile(file,text.data(),static_cast<DWORD>(text.size()),&written,nullptr)!=FALSE;
        const DWORD failure=ok?ERROR_WRITE_FAULT:GetLastError();CloseHandle(file);bytes+=written;
        return ok&&written==text.size()?0:failure;
    };
    unsigned err=tryWrite(log.*targetPath);
    if(err==ERROR_ACCESS_DENIED&&!log.fallbackDirectory.empty()){
        const auto fallback=std::move(log.fallbackDirectory);
        log.fallbackDirectory.clear();
        applyGuardPaths(log,fallback);
        err=tryWrite(log.*targetPath);
    }
    if(err&&err!=ERROR_FILE_TOO_LARGE&&!isTransientSharingError(err))log.lockedOut=true;
    return err;
}
}

void saveGuardLog(const char* pass,Snapshot& value,const std::vector<Guard>& guards,const std::vector<Registration>& registrations,const std::vector<AvCall>& calls) noexcept {
    auto& d=value.diagnostics;
    try {
        auto& log=guardLog();std::lock_guard<LabSync::Mutex> lock(log.lock);if(log.path.empty()||log.lockedOut){if(log.lockedOut)d.guardLogError=log.error;return;}
        if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,log.path.c_str(),-1,d.guardLogPath.data(),static_cast<int>(d.guardLogPath.size()),nullptr,nullptr)){d.guardLogError=GetLastError();return;}
        d.guardLogError=log.error;
        const unsigned index=std::strcmp(pass,"weakpoint")==0?2u:(std::strcmp(pass,"estimate")==0?1u:(std::strcmp(pass,"target incoming")==0?3u:0u));const auto now=GetTickCount64();
        const bool dataChanged=d.dataChanges!=0;const auto interval=d.limit==Limit::None&&!dataChanged?30000ULL:5000ULL;
        if(log.last[index]&&log.limits[index]==d.limit&&log.changes[index]==dataChanged&&now-log.last[index]<interval)return;
        log.last[index]=now;log.limits[index]=d.limit;log.changes[index]=dataChanged;
        if(log.bytes>=32ULL*1024*1024){log.error=d.guardLogError=ERROR_FILE_TOO_LARGE;return;}
        constexpr const char* limits[]={"none","calls","bytes","guards","single-read"};
        std::ostringstream out;out.imbue(std::locale::classic());out<<"{\"schema\":2,\"tick_ms\":"<<now<<",\"pid\":"<<GetCurrentProcessId()<<",\"pass\":\""<<pass<<"\",\"limit\":\""<<limits[static_cast<unsigned>(d.limit)]<<"\",\"reads\":"<<value.reads<<",\"bytes\":"<<value.bytes
            <<",\"guards\":"<<d.guards<<",\"unique_guards\":"<<d.uniqueGuards<<",\"guard_requests\":"<<d.guardRequests<<",\"duplicate_guards\":"<<d.duplicateGuards<<",\"data_changes\":"<<d.dataChanges
            <<",\"volatile_reads\":"<<d.volatileReads<<",\"provider_cache_hits\":"<<d.providerCacheHits<<",\"provider_cache_misses\":"<<d.providerCacheMisses<<",\"provider_cache_invalidations\":"<<d.providerCacheInvalidations<<",\"target\":";formId(out,value.targetId);
        out<<",\"weapon\":";formId(out,value.weaponId);
        out<<",\"failure\":{\"phase\":\""<<(d.failureSection?d.failureSection:"")<<"\",\"stage\":\""<<(d.guardFailureStage?d.guardFailureStage:"")<<"\",\"origin\":\""<<(d.guardFailureOrigin?d.guardFailureOrigin:"")<<"\",\"av_id\":";formId(out,d.guardFailureAvId);
        out<<",\"address\":";address(out,d.failureAddress);out<<",\"bytes\":"<<d.failureBytes<<",\"win32\":"<<d.win32<<",\"offset\":"<<d.guardFailureOffset<<",\"sample_bytes\":"<<d.guardFailureSampleBytes<<",\"expected\":";bytes(out,d.guardFailureExpected,d.guardFailureSampleBytes);out<<",\"actual\":";bytes(out,d.guardFailureActual,d.guardFailureSampleBytes)<<"},\"top_avifs\":[";
        for(unsigned i=0;i<d.topAvCount;++i){const auto& av=d.topAvs[i];if(i)out<<',';out<<"{\"id\":";formId(out,av.id);
            out<<",\"calls\":"<<av.calls<<",\"inclusive\":"<<av.inclusive<<",\"self\":"<<av.self<<",\"recursive\":"<<av.recursive<<",\"duplicate_inclusive\":"<<av.duplicates<<",\"origin\":\""<<(av.origin?av.origin:"")<<"\",\"stage\":\""<<(av.stage?av.stage:"")<<"\"}";
        }
        out<<"],\"av_calls\":[";
        for(unsigned i=0;i<calls.size();++i){const auto& call=calls[i];if(i)out<<',';out<<"{\"call\":"<<i<<",\"parent\":";if(call.parent==noAvCall)out<<"null";else out<<call.parent;
            out<<",\"id\":";formId(out,call.id);out<<",\"actor\":";address(out,call.actor);out<<",\"avif\":";address(out,call.avif);
            out<<",\"origin\":\""<<call.origin<<"\",\"depth\":"<<call.depth<<",\"begin_guard\":"<<call.begin<<",\"inclusive\":"<<call.guards<<",\"self\":"<<call.self<<",\"duplicate_inclusive\":"<<call.duplicates<<",\"memo_hit\":"<<(call.memo?"true":"false")<<",\"unwinding\":"<<(call.unwinding?"true":"false")<<'}';
        }
        out<<"],\"provider_slots\":[";bool first=true;
        for(unsigned i=0;i<guards.size();++i){const auto& guard=guards[i];if(!guard.providerUses)continue;if(!first)out<<',';first=false;
            out<<"{\"address\":";address(out,guard.address);out<<",\"guard_index\":"<<i<<",\"uses\":"<<guard.providerUses<<'}';
        }
        out<<"],\"registrations\":[";
        for(unsigned i=0;i<registrations.size();++i){const auto& guard=registrations[i];if(i)out<<',';out<<"{\"ordinal\":"<<i+1<<",\"address\":";address(out,guard.address);
            out<<",\"bytes\":"<<guard.bytes<<",\"guard_index\":"<<guard.index<<",\"added\":"<<(guard.added?"true":"false")<<",\"phase\":\""<<guard.phase<<"\",\"stage\":\""<<guard.stage<<"\",\"origin\":\""<<guard.origin<<"\",\"repeat\":"<<guard.repeat<<",\"av_call\":";
            if(guard.avCall==noAvCall)out<<"null";else out<<guard.avCall;out<<'}';
        }
        out<<"]}\n";const auto text=out.str();
        log.error=d.guardLogError=appendTraceLine(log,&GuardLog::path,log.bytes,text);d.guardLogWritten=d.guardLogError==0;
        if(d.guardLogWritten)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,log.path.c_str(),-1,d.guardLogPath.data(),static_cast<int>(d.guardLogPath.size()),nullptr,nullptr);
    }catch(...){d.guardLogError=ERROR_NOT_ENOUGH_MEMORY;}
}
void saveEpLog(const char* pass,Snapshot& value,const EpTrace& trace,const std::vector<Guard>&,const ReadOnly::Reader& source) noexcept {
    if(!trace.started)return;
    try {
        auto& log=guardLog();std::lock_guard<LabSync::Mutex> lock(log.lock);if(log.epPath.empty()||log.lockedOut){if(log.lockedOut)value.diagnostics.ep167LogError=log.epError;return;}
        auto& d=value.diagnostics;d.ep167LogError=log.epError;
        const unsigned index=std::strcmp(pass,"weakpoint")==0?2u:(std::strcmp(pass,"estimate")==0?1u:(std::strcmp(pass,"target incoming")==0?3u:0u));
        bool failed=!trace.complete||trace.dropped||trace.mathFailed;
        for(const auto& e:trace.entries)failed=failed||epBlocker(e);
        if(!failed){log.epFailed[index]=false;log.epKeys[index].clear();return;}
        std::ostringstream key;key.imbue(std::locale::classic());key<<"\"pass\":";jsonText(key,pass);key<<",\"weapon_form_id\":";formId(key,value.weaponId);key<<",\"target_form_id\":";formId(key,value.targetId);
        key<<",\"module\":";address(key,trace.base);key<<",\"player\":";address(key,trace.player);key<<",\"target\":";address(key,trace.target);key<<",\"weapon\":";address(key,trace.weapon);key<<",\"instance\":";address(key,trace.instance);
        key<<",\"enumeration_complete\":"<<(trace.complete?"true":"false")<<",\"advertised_count\":"<<trace.advertised<<",\"visited_count\":"<<trace.entries.size()<<",\"diagnostic_incomplete\":"<<(trace.dropped?"true":"false")<<",\"data_changed\":"<<(d.dataChanges?"true":"false");
        key<<",\"seed\":";epNumber(key,trace.seed);key<<",\"math_failed\":"<<(trace.mathFailed?"true":"false")<<",\"failure_stage\":";jsonText(key,trace.complete?"EP167 fold":trace.stage);key<<",\"failure_code\":";jsonText(key,code(trace.error==Code::Ready?Code::Ep167:trace.error));key<<",\"failure_reason\":";jsonText(key,trace.reason[0]?trace.reason:"See blocking entries / math result");
        key<<",\"entries\":[";
        for(unsigned i=0;i<trace.entries.size();++i){const auto& e=trace.entries[i];if(i)key<<',';bool unknown=epBlocker(e);
            for(const auto& a:e.avs)unknown=unknown||a.error!=Code::Ready;for(const auto& c:e.conditions)unknown=unknown||c.result==Truth::Unknown;
            key<<"{\"ordinal\":"<<e.ordinal<<",\"address\":";address(key,e.address);key<<",\"entry_form_id\":null,\"owner_address\":";address(key,e.owner);
            key<<",\"unknown_observation\":"<<(unknown?"true":"false")<<",\"blocking\":"<<(epBlocker(e)?"true":"false")<<",\"finished\":"<<(e.finished?"true":"false")<<",\"stage\":";jsonText(key,e.stage);key<<",\"reason\":";jsonText(key,e.reason);key<<",\"code\":";jsonText(key,code(e.error));
            key<<",\"operation\":"<<e.operation<<",\"condition_result\":"<<static_cast<unsigned>(e.effect.condition)<<",\"stored_scalar\":";epNumber(key,e.storedScalar);key<<",\"scalar\":";epNumber(key,e.effect.evaluatedValue);key<<",\"avif\":";address(key,e.avif);key<<",\"effective_av\":";epNumber(key,e.effect.actorValue);key<<",\"curve\":";address(key,e.curve);
            key<<",\"avs\":[";for(unsigned j=0;j<e.avs.size();++j){const auto& a=e.avs[j];if(j)key<<',';key<<"{\"form_id\":";if(a.id)formId(key,a.id);else key<<"null";key<<",\"address\":";address(key,a.address);key<<",\"actor\":";address(key,a.actor);key<<",\"depth\":"<<a.depth<<",\"value\":";epNumber(key,a.value);key<<",\"error\":";jsonText(key,code(a.error));key<<",\"reason\":";jsonText(key,a.reason);key<<'}';}
            key<<"],\"ctda\":[";for(unsigned j=0;j<e.conditions.size();++j){const auto& c=e.conditions[j];if(j)key<<',';key<<"{\"address\":";address(key,c.address);key<<",\"page\":"<<c.page<<",\"depth\":"<<c.depth<<",\"function\":"<<c.function<<",\"flags\":"<<c.flags<<",\"run_on\":"<<c.runOn<<",\"parameter\":";address(key,c.parameter);key<<",\"parameter_form_id\":";if(c.parameterId)formId(key,c.parameterId);else key<<"null";
                key<<",\"parameter2_raw\":";address(key,c.parameter2);key<<",\"observed\":";epNumber(key,c.observed);key<<",\"comparison\":";epNumber(key,c.comparison);key<<",\"result\":"<<static_cast<unsigned>(c.result)<<",\"error\":";jsonText(key,code(c.error));key<<",\"reason\":";jsonText(key,c.reason);if(c.function==560){key<<",\"keyword_source\":";address(key,c.keywordSource);key<<",\"keyword_method\":";address(key,c.keywordMethod);
                    const auto& b=c.replacement;key<<",\"b6\":{\"state\":";jsonText(key,b.state);key<<",\"resolved\":"<<(b.resolved?"true":"false")<<",\"extra\":";address(key,b.extra);key<<",\"instance\":";address(key,b.instance);key<<",\"getter\":";address(key,b.method);key<<",\"component\":";address(key,b.component);key<<'}';}key<<'}';}
            key<<"]}";
        }
        key<<']';const auto baseKey=key.str();

        std::ostringstream guardKey;guardKey.imbue(std::locale::classic());
        if(d.guardFailureStage){
            guardKey<<";guard={section=";jsonText(guardKey,d.failureSection?d.failureSection:"");
            guardKey<<",stage=";jsonText(guardKey,d.guardFailureStage);
            guardKey<<",origin=";jsonText(guardKey,d.guardFailureOrigin?d.guardFailureOrigin:"");
            guardKey<<",address=";address(guardKey,d.failureAddress);
            guardKey<<",bytes="<<d.failureBytes;
            guardKey<<",av_id=";formId(guardKey,d.guardFailureAvId);
            guardKey<<",offset="<<d.guardFailureOffset;
            guardKey<<",sample_bytes="<<d.guardFailureSampleBytes;
            guardKey<<",expected=";bytes(guardKey,d.guardFailureExpected,d.guardFailureSampleBytes);
            guardKey<<",actual=";bytes(guardKey,d.guardFailureActual,d.guardFailureSampleBytes);
            guardKey<<'}';
        }
        const auto fingerprint=baseKey+guardKey.str();
        if(log.epFailed[index]&&log.epKeys[index]==fingerprint)return;
        const auto now=GetTickCount64();if(now<log.epRetry)return;
        std::ostringstream out;out.imbue(std::locale::classic());SYSTEMTIME utc{};GetSystemTime(&utc);
        out<<"{\"schema\":1,\"event\":\"ep167_unknown\",\"utc\":\""<<std::setfill('0')<<std::setw(4)<<utc.wYear<<'-'<<std::setw(2)<<utc.wMonth<<'-'<<std::setw(2)<<utc.wDay<<'T'<<std::setw(2)<<utc.wHour<<':'<<std::setw(2)<<utc.wMinute<<':'<<std::setw(2)<<utc.wSecond<<'.'<<std::setw(3)<<utc.wMilliseconds<<"Z\",\"tick_ms\":"<<now<<",\"pid\":"<<GetCurrentProcessId()<<",\"trigger\":\""<<(log.epFailed[index]?"blocker_or_value_changed":"first_failure")<<"\","<<baseKey;

        out<<",\"owner_forms\":[";
        for(unsigned i=0;i<trace.entries.size();++i){if(i)out<<',';const auto owner=trace.entries[i].owner;std::array<unsigned char,0x28> a{},b{};unsigned id=0;
            if(ptr(owner)){const auto x=source.read(owner,a.data(),a.size());if(!x.error&&x.bytes==a.size()&&at<A>(a.data(),0)==trace.base+Rva::r8ad3720f8dff&&a[0x26]==0x73){const auto y=source.read(owner,b.data(),b.size());if(!y.error&&y.bytes==b.size()&&a==b)id=at<unsigned>(a.data(),0x20);}}
            out<<"{\"ordinal\":"<<trace.entries[i].ordinal<<",\"form_id\":";if(id)formId(out,id);else out<<"null";out<<",\"source\":\""<<(id?"separate read-only TESPerk header identity + reread":"unconfirmed; entry is not a TESForm")<<"\"}";
        }
        out<<"]}\n";const auto text=out.str();
        const unsigned error=appendTraceLine(log,&GuardLog::epPath,log.epBytes,text);
        log.epError=d.ep167LogError=error;if(error){log.epRetry=now+5000;return;}
        log.epKeys[index]=fingerprint;log.epFailed[index]=true;log.epRetry=now+5000;d.ep167LogWritten=true;
    }catch(...){value.diagnostics.ep167LogError=ERROR_NOT_ENOUGH_MEMORY;}
}
void saveResLog(Snapshot& value) noexcept {
    auto& incoming=value.incoming;
    if(!incoming.count&&incoming.resistanceCode==Code::Starting)return;
    try {
        auto& log=guardLog();std::lock_guard<LabSync::Mutex> lock(log.lock);if(log.resPath.empty()||log.lockedOut){if(log.lockedOut)incoming.diagnostics.res01LogError=value.diagnostics.res01LogError=log.resError;return;}
        incoming.diagnostics.res01LogError=log.resError;
        std::ostringstream key;key.imbue(std::locale::classic());
        key<<"\"target_form_id\":";formId(key,incoming.targetId);key<<",\"module\":";address(key,incoming.module);
        key<<",\"player\":";address(key,incoming.player);key<<",\"target\":";address(key,incoming.target);key<<",\"weapon\":";address(key,incoming.weapon);key<<",\"instance\":";address(key,incoming.instance);
        key<<",\"resistance_code\":";jsonText(key,code(incoming.resistanceCode));key<<",\"primary\":{\"type_id\":";formId(key,incoming.resistancePrimaryType);
        key<<",\"stage\":";jsonText(key,resistanceStageName(incoming.resistancePrimaryStage));key<<",\"state\":";jsonText(key,resistanceObservationName(incoming.resistancePrimaryState));
        key<<",\"code\":";jsonText(key,code(incoming.resistancePrimaryCode));key<<",\"reason\":";jsonText(key,incoming.resistancePrimaryReason.data());key<<"}";
        const auto& ep37=incoming.ep37;
        key<<",\"ep37\":{\"captured\":"<<(ep37.captured?"true":"false")<<",\"complete\":"<<(ep37.complete?"true":"false")
            <<",\"truncated\":"<<(ep37.truncated?"true":"false")<<",\"advertised\":"<<ep37.advertised
            <<",\"visited\":"<<ep37.visited<<",\"matched\":"<<ep37.matched<<",\"rejected\":"<<ep37.rejected
            <<",\"unknown\":"<<ep37.unknown<<",\"fold_captured\":"<<(ep37.foldCaptured?"true":"false")
            <<",\"seed\":";epNumber(key,ep37.seed);key<<",\"result\":";epNumber(key,ep37.result);
        key<<",\"fold_error\":"<<static_cast<unsigned>(ep37.foldError)<<",\"code\":";jsonText(key,code(ep37.code));
        key<<",\"reason\":";jsonText(key,ep37.reason.data());key<<",\"candidates\":[";
        for(unsigned i=0;i<ep37.visited&&i<ep37.candidates.size();++i){
            const auto& candidate=ep37.candidates[i];if(i)key<<',';
            key<<"{\"ordinal\":"<<i<<",\"entry\":";address(key,candidate.entry);key<<",\"owner\":";address(key,candidate.owner);
            key<<",\"owner_form_id\":";if(candidate.ownerId)formId(key,candidate.ownerId);else key<<"null";
            key<<",\"function_data\":";address(key,candidate.functionData);key<<",\"context_pages\":";address(key,candidate.contextPages);
            key<<",\"operation\":"<<candidate.operation<<",\"context_count\":"<<candidate.contextCount
                <<",\"flags\":"<<static_cast<unsigned>(candidate.flags)<<",\"condition\":"<<static_cast<int>(candidate.condition)
                <<",\"condition_state\":";jsonText(key,candidate.condition==CombatMath::Condition::Matched?"MATCHED":
                    (candidate.condition==CombatMath::Condition::Rejected?"REJECTED":"UNKNOWN"));
            key<<",\"stored_scalar\":";epNumber(key,candidate.storedScalar);key<<",\"evaluated_value\":";epNumber(key,candidate.evaluatedValue);
            key<<",\"curve\":";address(key,candidate.curve);key<<",\"curve_evaluated\":"<<(candidate.curveEvaluated?"true":"false");
            key<<",\"actor_value_present\":"<<(candidate.actorValuePresent?"true":"false")<<",\"actor_value\":";epNumber(key,candidate.actorValue);
            key<<",\"error\":";jsonText(key,code(candidate.code));key<<",\"reason\":";jsonText(key,candidate.reason.data());
            key<<",\"ctda\":[";
            for(unsigned j=0;j<candidate.conditionCount&&j<candidate.conditions.size();++j){
                const auto& condition=candidate.conditions[j];if(j)key<<',';
                key<<"{\"node\":";address(key,condition.node);key<<",\"parameter\":";address(key,condition.parameter);
                key<<",\"parameter_form_id\":";if(condition.parameterId)formId(key,condition.parameterId);else key<<"null";key<<",\"page\":"<<condition.page
                    <<",\"function\":"<<condition.function<<",\"flags\":"<<static_cast<unsigned>(condition.flags)
                    <<",\"run_on\":"<<static_cast<unsigned>(condition.runOn)<<",\"result\":"<<static_cast<int>(condition.result)
                    <<",\"result_state\":";jsonText(key,condition.result==Truth::Accepted?"ACCEPTED":
                        (condition.result==Truth::Rejected?"REJECTED":"UNKNOWN"));key
                    <<",\"error\":";jsonText(key,code(condition.code));key<<",\"reason\":";
                jsonText(key,condition.reason.data());key<<'}';
            }
            key<<"]}";
        }
        key<<"]},\"types\":[";
        for(unsigned i=0;i<incoming.count;++i){
            const auto& type=incoming.types[i];if(i)key<<',';
            const auto* trace=traceFor(incoming,type.id);
            key<<"{\"type_id\":";formId(key,type.id);key<<",\"avif\":";address(key,type.resistance.avif);key<<",\"kind\":";jsonText(key,resistanceKindName(type.resistance.kind));
            key<<",\"applicable\":"<<(type.resistance.applicable?"true":"false")<<",\"bypass\":"<<(type.resistanceBypass?"true":"false");
            key<<",\"process_code\":";jsonText(key,code(type.code));key<<",\"channel\":{\"incoming_multiplier\":";
            epNumber(key,type.channel.incomingMultiplier);key<<",\"type_multiplier\":";epNumber(key,type.channel.typeMultiplier);key<<'}';
            key<<",\"matching_effect\":{\"captured\":"<<(trace&&trace->matchingEffect.captured?"true":"false")<<",\"effect\":";
            address(key,trace?trace->matchingEffect.effect:0);key<<",\"effect_vtable\":";
            address(key,trace?trace->matchingEffect.effectVtable:0);key<<",\"item\":";
            address(key,trace?trace->matchingEffect.item:0);key<<",\"magic\":";
            address(key,trace?trace->matchingEffect.magic:0);key<<",\"magic_vtable\":";
            address(key,trace?trace->matchingEffect.magicVtable:0);key<<",\"form_id\":";
            formId(key,trace?trace->matchingEffect.formId:0);key<<",\"form_type\":"<<static_cast<unsigned>(trace?trace->matchingEffect.formType:0);
            key<<",\"expected_form_type\":"<<static_cast<unsigned>(trace?trace->matchingEffect.expectedFormType:0)<<",\"primary_match\":";
            key<<(trace&&trace->matchingEffect.primary?"true":"false")<<",\"secondary_match\":"<<(trace&&trace->matchingEffect.secondary?"true":"false")<<'}';
            static const ResistanceEp94Trace noEp94{};
            const auto& ep94=trace?trace->ep94:noEp94;
            key<<",\"ep94\":{\"captured\":"<<(ep94.captured?"true":"false")<<",\"complete\":"<<(ep94.complete?"true":"false")
                <<",\"truncated\":"<<(ep94.truncated?"true":"false")<<",\"type_id\":";formId(key,ep94.typeId);
            key<<",\"advertised\":"<<ep94.advertised<<",\"visited\":"<<ep94.visited<<",\"matched\":"<<ep94.matched
                <<",\"rejected\":"<<ep94.rejected<<",\"unknown\":"<<ep94.unknown
                <<",\"fold_captured\":"<<(ep94.foldCaptured?"true":"false")<<",\"seed\":";epNumber(key,ep94.seed);
            key<<",\"result\":";epNumber(key,ep94.result);key<<",\"fold_error\":"<<static_cast<unsigned>(ep94.foldError)
                <<",\"code\":";jsonText(key,code(ep94.code));key<<",\"reason\":";jsonText(key,ep94.reason.data());
            key<<",\"candidates\":[";
            for(unsigned candidateIndex=0;candidateIndex<ep94.visited&&candidateIndex<ep94.candidates.size();++candidateIndex){
                const auto& candidate=ep94.candidates[candidateIndex];if(candidateIndex)key<<',';
                key<<"{\"ordinal\":"<<candidateIndex<<",\"entry\":";address(key,candidate.entry);key<<",\"owner\":";address(key,candidate.owner);
                key<<",\"owner_form_id\":";if(candidate.ownerId)formId(key,candidate.ownerId);else key<<"null";
                key<<",\"function_data\":";address(key,candidate.functionData);key<<",\"context_pages\":";address(key,candidate.contextPages);
                key<<",\"operation\":"<<candidate.operation<<",\"context_count\":"<<candidate.contextCount
                    <<",\"flags\":"<<static_cast<unsigned>(candidate.flags)<<",\"condition\":"<<static_cast<int>(candidate.condition)
                    <<",\"condition_state\":";jsonText(key,candidate.condition==CombatMath::Condition::Matched?"MATCHED":
                        (candidate.condition==CombatMath::Condition::Rejected?"REJECTED":"UNKNOWN"));
                key<<",\"stored_scalar\":";epNumber(key,candidate.storedScalar);key<<",\"evaluated_value\":";epNumber(key,candidate.evaluatedValue);
                key<<",\"curve\":";address(key,candidate.curve);key<<",\"curve_input\":";epNumber(key,candidate.curveInput);
                key<<",\"curve_evaluated\":"<<(candidate.curveEvaluated?"true":"false")<<",\"curve_fallback\":"
                    <<(candidate.curveFallback?"true":"false")<<",\"avif\":";address(key,candidate.avif);
                key<<",\"actor_value_present\":"<<(candidate.actorValuePresent?"true":"false")<<",\"actor_value\":";
                epNumber(key,candidate.actorValue);key<<",\"reached\":"<<(candidate.reached?"true":"false")
                    <<",\"folded_value\":";epNumber(key,candidate.foldedValue);key<<",\"error\":";
                jsonText(key,code(candidate.code));key<<",\"reason\":";jsonText(key,candidate.reason.data());key<<",\"ctda\":[";
                for(unsigned conditionIndex=0;conditionIndex<candidate.conditionCount&&conditionIndex<candidate.conditions.size();++conditionIndex){
                    const auto& condition=candidate.conditions[conditionIndex];if(conditionIndex)key<<',';
                    key<<"{\"node\":";address(key,condition.node);key<<",\"parameter\":";address(key,condition.parameter);
                    key<<",\"parameter_form_id\":";if(condition.parameterId)formId(key,condition.parameterId);else key<<"null";
                    key<<",\"parameter_form_type\":"<<static_cast<unsigned>(condition.parameterFormType);
                    key<<",\"context\":";address(key,condition.context);key<<",\"context_form_id\":";
                    if(condition.contextId)formId(key,condition.contextId);else key<<"null";
                    key<<",\"context_form_type\":"<<static_cast<unsigned>(condition.contextFormType)
                        <<",\"context_kind\":";jsonText(key,ep94ContextKindName(condition.contextKind));
                    key<<",\"page\":"<<condition.page<<",\"function\":"<<condition.function<<",\"function_name\":";
                    const char* functionName=ep94FunctionName(condition.function);
                    if(functionName)jsonText(key,functionName);else key<<"null";
                    key<<",\"operator_code\":"<<static_cast<unsigned>(condition.operatorCode)
                        <<",\"flags\":"<<static_cast<unsigned>(condition.flags)<<",\"run_on\":"
                        <<static_cast<unsigned>(condition.runOn)<<",\"observed\":";epNumber(key,condition.observed);
                    key<<",\"comparison\":";epNumber(key,condition.comparison);
                    key<<",\"result\":"<<static_cast<int>(condition.result)<<",\"result_state\":";
                    jsonText(key,condition.result==Truth::Accepted?"ACCEPTED":(condition.result==Truth::Rejected?"REJECTED":"UNKNOWN"));
                    key<<",\"error\":";jsonText(key,code(condition.code));key<<",\"reason\":";
                    jsonText(key,condition.reason.data());key<<'}';
                }
                key<<"]}";
            }
            key<<"]}";
            static const ResistanceEquipmentTrace noEquipment{};
            const auto& equipment=trace?trace->equipment:noEquipment;
            key<<",\"equipment\":{\"captured\":"<<(equipment.captured?"true":"false")<<",\"inventory\":";
            address(key,equipment.inventory);key<<",\"inventory_vtable\":";address(key,equipment.inventoryVtable);
            key<<",\"vector\":{\"begin\":";address(key,equipment.begin);key<<",\"end\":";address(key,equipment.end);
            key<<",\"capacity\":";address(key,equipment.capacity);key<<",\"stride\":56,\"observed\":"<<equipment.observed<<"}";
            key<<",\"bypass_keyword\":";address(key,equipment.bypassKeyword);key<<",\"alias_manager\":";
            address(key,equipment.aliasManager);key<<",\"actor_map\":{\"buckets\":";address(key,equipment.aliasMapBuckets);
            key<<",\"capacity\":";address(key,equipment.aliasMapCapacity);key<<",\"form_id\":";formId(key,equipment.aliasMapFormId);
            key<<",\"hash\":";address(key,equipment.aliasMapHash);key<<",\"start\":"<<equipment.aliasMapStart;
            key<<",\"visited\":"<<equipment.aliasMapVisited<<",\"result\":";
            jsonText(key,equipment.aliasMapResult==1?"MISS":(equipment.aliasMapResult==2?"HIT":
                (equipment.aliasMapResult==3?"INVALID":(equipment.aliasMapResult==4?"CYCLE":"NOT_RUN"))));
            key<<'}'<<",\"keyword_list\":";address(key,equipment.keywordList);
            key<<",\"keyword_list_count\":"<<equipment.keywordListCount<<",\"bypass\":"<<static_cast<unsigned>(equipment.bypass);
            key<<",\"target_scale_avif\":";address(key,equipment.targetScaleAvif);key<<",\"target_scale\":";epNumber(key,equipment.targetScale);
            key<<",\"target_scale_defaulted\":"<<(equipment.targetScaleDefaulted?"true":"false");
            key<<",\"selected\":"<<equipment.selected<<",\"ep85_candidates\":"<<equipment.ep85Candidates;
            key<<",\"items_truncated\":"<<(equipment.itemsTruncated?"true":"false")<<",\"items\":[";
            for(unsigned itemIndex=0;itemIndex<equipment.itemCount;++itemIndex){
                const auto& item=equipment.items[itemIndex];if(itemIndex)key<<',';
                key<<"{\"item\":";address(key,item.item);key<<",\"base\":";address(key,item.base);
                key<<",\"form_id\":";formId(key,item.formId);key<<",\"form_type\":"<<static_cast<unsigned>(item.formType);
                key<<",\"visit_mask\":"<<item.visitMask<<",\"instance\":";address(key,item.instance);
                key<<",\"data\":";address(key,item.data);key<<",\"row_count\":"<<item.rowCount<<",\"matching_rows\":"<<item.matchingRows;
                key<<",\"curve\":";address(key,item.curve);key<<",\"curve_used\":"<<(item.curveUsed?"true":"false");
                key<<",\"broken\":"<<(item.broken?"true":"false")<<",\"duplicate\":"<<(item.duplicate?"true":"false");
                key<<",\"selected\":"<<(item.selected?"true":"false")<<",\"condition\":";epNumber(key,item.condition);
                key<<",\"condition_bonus\":";epNumber(key,item.conditionBonus);key<<",\"raw_value\":";epNumber(key,item.rawValue);
                key<<",\"effective_value\":";epNumber(key,item.effectiveValue);key<<",\"scaled_value\":";epNumber(key,item.scaledValue);
                key<<",\"rounded_value\":";epNumber(key,item.roundedValue);key<<'}';
            }
            key<<"]}";
            key<<",\"state\":";jsonText(key,type.resistance.state==DamageInputState::Ready?"READY":(type.resistance.state==DamageInputState::Estimate?"ESTIMATE":"UNKNOWN"));
            key<<",\"code\":";jsonText(key,code(type.resistance.code));key<<",\"gate\":"<<static_cast<unsigned>(type.resistance.normalizedGate);
            key<<",\"gate_state\":";jsonText(key,type.resistance.normalizedGate==Truth::Accepted?"ACCEPTED":(type.resistance.normalizedGate==Truth::Rejected?"REJECTED":"UNKNOWN"));
            key<<",\"before_ep37\":";epNumber(key,type.resistance.beforeEp37);key<<",\"after_ep37\":";epNumber(key,type.resistance.afterEp37);
            key<<",\"source_scale\":";epNumber(key,type.resistance.sourceScale);
            key<<",\"normalization\":{\"blend\":";epNumber(key,type.resistance.normalizedBlend);key<<",\"source_level\":";epNumber(key,type.resistance.normalizedSourceLevel);
            key<<",\"target_level\":";epNumber(key,type.resistance.normalizedTargetLevel);key<<",\"level\":";epNumber(key,type.resistance.normalizedLevel);
            key<<",\"minimum\":";epNumber(key,type.resistance.normalizedMinimum);key<<",\"maximum\":";epNumber(key,type.resistance.normalizedMaximum);key<<'}';
            key<<",\"mode\":";jsonText(key,type.resistance.mode==ArmorMode::Power?"POWER":"PERCENTAGE");
            key<<",\"ep37_applied\":"<<(type.resistance.ep37Applied?"true":"false")<<",\"parameters\":{\"damage_factor\":";epNumber(key,type.resistance.parameters.damageFactor);
            key<<",\"damage_base\":";epNumber(key,type.resistance.parameters.damageBase);key<<",\"armor_factor\":";epNumber(key,type.resistance.parameters.armorFactor);
            key<<",\"armor_base\":";epNumber(key,type.resistance.parameters.armorBase);key<<",\"exponent\":";epNumber(key,type.resistance.parameters.exponent);
            key<<",\"max_reduction\":";epNumber(key,type.resistance.parameters.maxReduction);key<<",\"min_reduction\":";epNumber(key,type.resistance.parameters.minReduction);
            key<<",\"square_power\":"<<(type.resistance.parameters.squarePower?"true":"false")<<"},\"steps\":[";
            const unsigned traceCount=trace?trace->count:0;
            for(unsigned j=0;j<traceCount;++j){
                const auto& step=trace->steps[j];if(j)key<<',';
                key<<"{\"stage\":";jsonText(key,resistanceStageName(step.stage));key<<",\"state\":";jsonText(key,resistanceObservationName(step.state));
                key<<",\"code\":";jsonText(key,code(step.code));key<<",\"value\":";epNumber(key,step.value);key<<",\"reason\":";jsonText(key,step.reason.data());key<<'}';
            }
            key<<"]}";
        }
        key<<']';
        const auto fingerprint=key.str();
        if(log.resLogged&&log.resKey==fingerprint)return;
        const auto now=GetTickCount64();if(now<log.resRetry)return;
        std::ostringstream out;out.imbue(std::locale::classic());SYSTEMTIME utc{};GetSystemTime(&utc);
        out<<"{\"schema\":1,\"event\":\"res01_trace\",\"utc\":\""<<std::setfill('0')<<std::setw(4)<<utc.wYear<<'-'<<std::setw(2)<<utc.wMonth<<'-'<<std::setw(2)<<utc.wDay<<'T'<<std::setw(2)<<utc.wHour<<':'<<std::setw(2)<<utc.wMinute<<':'<<std::setw(2)<<utc.wSecond<<'.'<<std::setw(3)<<utc.wMilliseconds<<"Z\",\"tick_ms\":"<<now<<",\"pid\":"<<GetCurrentProcessId();
        out<<",\"trigger\":\""<<(log.resLogged?"state_changed":"first_sample")<<"\",\"pass\":\"incoming\",\"reads\":"<<incoming.reads<<",\"bytes\":"<<incoming.bytes
            <<",\"count\":"<<incoming.count<<",\"resistance_ready\":"<<incoming.resistanceReady<<",\"resistance_bypass\":"<<incoming.resistanceBypassed<<",\"resistance_not_required\":"<<incoming.resistanceNotRequired<<','<<fingerprint<<"}\n";
        const auto text=out.str();
        const unsigned error=appendTraceLine(log,&GuardLog::resPath,log.resBytes,text);
        log.resError=incoming.diagnostics.res01LogError=value.diagnostics.res01LogError=error;
        if(error){log.resRetry=now+5000;return;}
        log.resKey=fingerprint;log.resLogged=true;log.resRetry=now+5000;
        incoming.diagnostics.res01LogWritten=value.diagnostics.res01LogWritten=true;
    }catch(...){incoming.diagnostics.res01LogError=value.diagnostics.res01LogError=ERROR_NOT_ENOUGH_MEMORY;}
}
}
using namespace detail;
void configureGuardLog(const std::wstring& directory,const std::wstring& fallbackDirectory) noexcept {
    try{auto& log=guardLog();std::lock_guard<LabSync::Mutex> lock(log.lock);
        if(directory.empty()){
            log.path.clear();log.epPath.clear();log.resPath.clear();log.resistanceLogging.store(false,std::memory_order_relaxed);
            log.fallbackDirectory.clear();log.lockedOut=false;
            log.last={};log.limits={Limit::None,Limit::None,Limit::None,Limit::None};log.changes={};
            log.bytes=0;log.error=0;
            log.epKeys={};log.epFailed={};log.epBytes=0;log.epRetry=0;log.epError=0;
            log.resKey.clear();log.resLogged=false;log.resBytes=0;log.resRetry=0;log.resError=0;
            return;
        }
        const auto base=std::filesystem::path(directory);
        if(!log.path.empty()&&std::filesystem::path(log.path).parent_path()==base&&log.fallbackDirectory==fallbackDirectory&&!log.lockedOut)return;

        applyGuardPaths(log,directory);
        log.resistanceLogging.store(!log.resPath.empty(),std::memory_order_relaxed);
        log.fallbackDirectory=fallbackDirectory;
        log.lockedOut=false;
        log.last={};log.limits={Limit::None,Limit::None,Limit::None,Limit::None};log.changes={};
        log.bytes=0;log.error=0;
        log.epKeys={};log.epFailed={};log.epBytes=0;log.epRetry=0;log.epError=0;
        log.resKey.clear();log.resLogged=false;log.resBytes=0;log.resRetry=0;log.resError=0;
    }catch(...){}
}
#ifdef MORE_DIAGNOSTICS_TEST
GuardLogPaths guardLogPathsForTest() noexcept {
    auto& log=guardLog();std::lock_guard<LabSync::Mutex> lock(log.lock);
    return {log.path,log.epPath,log.resPath};
}
#endif
}
