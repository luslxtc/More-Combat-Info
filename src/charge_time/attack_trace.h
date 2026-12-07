#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "attack_prediction.h"
#include "../distance/platform_layout.h"
#include "../runtime/sync.h"
#include <Windows.h>
#undef near
#undef far
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <limits>
#include <mutex>
#include <ostream>
#include <string>
#include <vector>

namespace AttackPrediction {
namespace detail {
using A=ReadOnly::Address;
using CombatMath::Truth;
using CombatMath::ArmorMode;
using CombatMath::ArmorParameters;
constexpr float missing=CombatMath::unknown;
constexpr A imageSize=HudLayout::imageSize;
struct Failure {Code code;const char* detail=nullptr;};
inline bool fatal(const Failure& f){return f.code==Code::Budget||f.code==Code::Changed;}
inline void need(bool b,Code c,const char* detail=nullptr){if(!b)throw Failure{c,detail};}
template<class T> T at(const unsigned char* b,std::size_t n){T v{};std::memcpy(&v,b+n,sizeof(v));return v;}
inline bool ptr(A a){return !(a&7)&&ReadOnly::range(a,8);}
inline void note(Estimate& e,Code c){if(c!=Code::Ready)e.issues|=1ull<<static_cast<unsigned>(c);}

constexpr std::array<unsigned,16> categoryIds{0x0035206E,0x002C9A38,0x002C99E1,0x002C9A37,
    0x002C99E0,0x002C99DD,0x003440A1,0x003440A6,0x0001BC1B,0x0023A0EA,0x0018ACC8,
    0x0023A067,0x0018912C,0x00312D66,0x0052CFB0,0x00563B89};
constexpr unsigned noAvCall=0xFFFFFFFF;

constexpr bool ep167IgnoredLastShotPerk(unsigned perk) noexcept {
    return perk==0x006069EDu||perk==0x0077176Bu;
}

constexpr unsigned char mgefFormType=0x20;
inline float nativeTruncateInteger(float value){
    if(!std::isfinite(value)||value<=static_cast<float>(std::numeric_limits<int>::min())||value>=static_cast<float>(std::numeric_limits<int>::max()))return missing;
    const auto truncated=static_cast<int>(std::trunc(value));
    return static_cast<float>(truncated);
}
struct Guard {
    A address;std::vector<unsigned char> data;
    const char* phase;const char* stage;const char* origin;
    unsigned avCall,repeat;
    unsigned providerUses=0;
};
struct Registration {
    A address;unsigned bytes,index;
    const char* phase;const char* stage;const char* origin;
    unsigned avCall,repeat;
    bool added;
};
struct SeenGuard {
    unsigned index,count;
};
struct AvCall {
    A actor,avif;const char* origin;
    unsigned id=0,parent=noAvCall,depth=0,begin=0,guards=0,self=0,duplicates=0;
    bool memo=false,unwinding=false;
};
struct EpAv {
    A actor=0,address=0;unsigned id=0,depth=0;
    float value=missing;Code error=Code::Ready;const char* reason="";
};
struct KeywordReplacement {
    A extra=0,instance=0,method=0,component=0;
    const char* state="not queried";bool resolved=false;
};
struct EpCondition {
    A address=0,parameter=0,parameter2=0;unsigned page=0,depth=0,function=0,parameterId=0,flags=0,runOn=0;
    float observed=missing,comparison=missing;Truth result=Truth::Unknown;
    Code error=Code::Ready;const char* reason="";
    A keywordSource=0,keywordMethod=0;
    KeywordReplacement replacement{};
};
struct EpEntry {
    A address=0,owner=0,avif=0,curve=0;
    unsigned ordinal=0,operation=0;const char* stage="entry",*reason="";
    Code error=Code::Ready;CombatMath::RangeEffect effect{};float storedScalar=missing;
    bool finished=false,constant=false;
    std::vector<EpAv> avs;std::vector<EpCondition> conditions;
};
struct EpTrace {
    bool started=false,complete=false,dropped=false,mathFailed=false;
    unsigned advertised=0,active=noAvCall;A base=0,player=0,target=0,weapon=0,instance=0;
    float seed=missing;const char* stage="descriptor",*reason="";Code error=Code::Ready;
    std::vector<EpEntry> entries;
};
struct GuardLog {
    LabSync::Mutex lock;std::wstring path,fallbackDirectory;
    bool lockedOut=false;
    std::array<ULONGLONG,4> last{};
    std::array<Limit,4> limits{Limit::None,Limit::None,Limit::None,Limit::None};
    std::array<bool,4> changes{};
    std::uint64_t bytes=0;unsigned error=0;
    std::wstring epPath;std::array<std::string,4> epKeys{};std::array<bool,4> epFailed{};
    std::uint64_t epBytes=0,epRetry=0;unsigned epError=0;
    std::wstring resPath;std::string resKey;bool resLogged=false;
    std::atomic<bool> resistanceLogging{false};
    std::uint64_t resBytes=0,resRetry=0;unsigned resError=0;
};
inline void address(std::ostream& out,A value){out<<'"'<<"0x"<<std::hex<<std::uppercase<<std::setw(16)<<std::setfill('0')<<value<<std::dec<<'"';}
inline void formId(std::ostream& out,unsigned value){out<<'"'<<std::hex<<std::uppercase<<std::setw(8)<<std::setfill('0')<<value<<std::dec<<'"';}
inline std::ostream& bytes(std::ostream& out,const std::array<unsigned char,16>& data,unsigned count){
    out<<'[';
    for(unsigned i=0;i<count;++i){if(i)out<<',';out<<static_cast<unsigned>(data[i]);}
    out<<']';return out;
}
void saveEpLog(const char*,Snapshot&,const EpTrace&,const std::vector<Guard>&,const ReadOnly::Reader&) noexcept;
inline void jsonText(std::ostream& out,const char* text){
    out<<'"';for(const unsigned char* p=reinterpret_cast<const unsigned char*>(text?text:"");*p;++p){
        if(*p=='"'||*p=='\\')out<<'\\'<<*p;else if(*p<32)out<<"\\u00"<<std::hex<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(*p)<<std::dec;else out<<*p;
    }out<<'"';
}
inline void epNumber(std::ostream& out,float value){
    unsigned bits=0;std::memcpy(&bits,&value,4);
    out<<"{\"value\":";
    if(std::isfinite(value)){
        char buf[32]{};
        const auto res=std::to_chars(buf,buf+sizeof(buf),value,std::chars_format::general,9);
        if(res.ec==std::errc())out.write(buf,res.ptr-buf);
        else out<<"null";
    }else out<<"null";
    out<<",\"bits\":";formId(out,bits);out<<'}';
}
inline const char* ep94FunctionName(unsigned function) noexcept {

    return function==5001?"GetIsForm":nullptr;
}
inline const char* ep94ContextKindName(unsigned kind) noexcept {
    switch(kind){case 0:return "ACTOR";case 1:return "WEAPON";case 2:return "FORM";default:return "UNKNOWN";}
}
inline ResistanceObservation observed(float value) noexcept {
    return std::isfinite(value)?(value==0?ResistanceObservation::Zero:ResistanceObservation::Ready):ResistanceObservation::Unknown;
}
inline ResistanceObservation failed(Code code) noexcept {
    return code==Code::Read||code==Code::Changed||code==Code::Budget?ResistanceObservation::Error:ResistanceObservation::Unknown;
}
inline const char* resistanceKindName(ResistanceKind kind) noexcept {
    switch(kind){
    case ResistanceKind::Bypass:return "BYPASS";case ResistanceKind::Physical:return "PHYSICAL";
    case ResistanceKind::Fire:return "FIRE";case ResistanceKind::Frost:return "FROST";
    case ResistanceKind::Energy:return "ENERGY";case ResistanceKind::Electric:return "ELECTRIC";
    case ResistanceKind::RadiationIngestion:return "RADIATION_INGESTION";
    case ResistanceKind::RadiationExposure:return "RADIATION_EXPOSURE";
    case ResistanceKind::Poison:return "POISON";case ResistanceKind::Percentage:return "PERCENTAGE";
    }
    return "UNKNOWN";
}
inline void resistanceStep(ResistanceTrace& trace,ResistanceStage stage,ResistanceObservation state,Code code,float value,const char* reason) noexcept {
    ResistanceStep* slot=nullptr;
    for(unsigned i=0;i<trace.count;++i)if(trace.steps[i].stage==stage){slot=&trace.steps[i];break;}
    if(!slot){
        if(trace.count>=trace.steps.size())return;
        slot=&trace.steps[trace.count++];
    }
    slot->stage=stage;slot->state=state;slot->code=code;slot->value=value;slot->reason.fill(0);
    if(reason)std::snprintf(slot->reason.data(),slot->reason.size(),"%s",reason);
}
inline void resistanceFailure(ResistanceTrace& trace,ResistanceStage stage,const Failure& f) noexcept {
    resistanceStep(trace,stage,failed(f.code),f.code,missing,f.detail?f.detail:reason(f.code));
}
inline ResistanceTrace* traceFor(Incoming& out,std::uint32_t typeId) noexcept {
    if(!out.resistanceTrace)return nullptr;
    auto& set=*out.resistanceTrace;
    for(unsigned i=0;i<set.count;++i)if(set.types[i].typeId==typeId)return &set.types[i].trace;
    if(set.count>=set.types.size())return nullptr;
    auto& entry=set.types[set.count++];entry.typeId=typeId;entry.trace={};return &entry.trace;
}
inline const ResistanceTrace* traceFor(const Incoming& out,std::uint32_t typeId) noexcept {
    if(!out.resistanceTrace)return nullptr;
    const auto& set=*out.resistanceTrace;
    for(unsigned i=0;i<set.count;++i)if(set.types[i].typeId==typeId)return &set.types[i].trace;
    return nullptr;
}
inline void updateResistancePrimary(Incoming& out) noexcept {
    out.resistancePrimaryCode=Code::Ready;
    out.resistancePrimaryState=ResistanceObservation::NotRead;
    out.resistancePrimaryStage=ResistanceStage::Applicability;
    out.resistancePrimaryType=0;out.resistancePrimaryReason.fill(0);
    for(unsigned i=0;i<out.count;++i){
        const auto& type=out.types[i];
        const auto* trace=traceFor(out,type.id);if(!trace)continue;
        for(unsigned j=0;j<trace->count;++j){
            const auto& step=trace->steps[j];
            if(step.state!=ResistanceObservation::Unknown&&step.state!=ResistanceObservation::Error)continue;
            out.resistancePrimaryCode=step.code;
            out.resistancePrimaryState=step.state;
            out.resistancePrimaryStage=step.stage;
            out.resistancePrimaryType=type.id;
            std::snprintf(out.resistancePrimaryReason.data(),out.resistancePrimaryReason.size(),"%s",step.reason.data());
            return;
        }
    }
}
inline bool epBlocker(const EpEntry& e){return !e.finished||!CombatMath::predictEntryPoint(1,&e.effect,1,true);}
void saveGuardLog(const char* pass,Snapshot& value,const std::vector<Guard>& guards,const std::vector<Registration>& registrations,const std::vector<AvCall>& calls) noexcept;
void saveResLog(Snapshot& value) noexcept;
GuardLog& guardLog();
bool resistanceLogEnabled() noexcept;
}
}
