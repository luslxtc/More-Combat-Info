#pragma once

#include "attack_trace.h"
#include "actor_reader.h"
#include "ep36_policy.generated.h"
#include "ep36_policy_retail.h"
#include "../generated/runtime_rvas.generated.h"
#include "../damage_retention/retention.h"
#include "../combat_math/attack_bonuses.h"
#include "../combat_math/damage_prediction.h"
#include <Windows.h>
#undef near
#undef far
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace AttackPrediction {
namespace query {
namespace {
using namespace detail;
struct Section {
    Diagnostics& d;const char* old;
    Section(Diagnostics& value,const char* name):d(value),old(value.section){d.section=name;}
    ~Section(){d.section=old;}
};
struct Reads final:ReadOnly::Reader {
    const ReadOnly::Reader& source;Snapshot& out;
    std::vector<Guard> guards;
    std::vector<Registration> registrations;
    std::vector<AvCall> avCalls;
    std::map<std::pair<A,std::size_t>,SeenGuard> occurrences;
    const char* pass;const char* avStage=nullptr;unsigned activeAv=noAvCall;
    EpTrace ep;
    Reads(const ReadOnly::Reader& r,Snapshot& s,const char* name):source(r),out(s),pass(name){}
    ~Reads(){try{summarize();saveGuardLog(pass,out,guards,registrations,avCalls);saveEpLog(pass,out,ep,guards,source);}catch(...){out.diagnostics.guardLogError=ERROR_NOT_ENOUGH_MEMORY;}}
    template<class F> void epObserve(F&& f) noexcept {try{if(ep.started)f(ep);}catch(...){ep.dropped=true;}}
    void epStage(const char* stage) noexcept {ep.stage=stage;if(ep.active<ep.entries.size())ep.entries[ep.active].stage=stage;}
    void epAv(A actor,A a,unsigned id,unsigned depth,float value,Code error=Code::Ready,const char* reason="") noexcept {
        epObserve([&](EpTrace& t){if(t.active<t.entries.size())t.entries[t.active].avs.push_back({actor,a,id,depth,value,error,reason});});
    }
    void epMath(const CombatMath::AttackResult& value) noexcept {ep.seed=value.ep167Seed.value;ep.mathFailed=ep.complete&&value.ep167Seed&&!value.additive;}
    void failureStage() const {
        auto& d=out.diagnostics;d.guardFailureStage=avStage?avStage:d.section;d.guardFailureAvId=activeAv==noAvCall?0:avCalls[activeAv].id;
    }
    void summarize(){
        auto& d=out.diagnostics;d.uniqueGuards=static_cast<unsigned>(occurrences.size());
        std::map<unsigned,GuardAv> totals;
        for(const auto& call:avCalls){auto& sum=totals[call.id];sum.id=call.id;++sum.calls;sum.inclusive+=call.guards;sum.self+=call.self;sum.recursive+=call.parent!=noAvCall;sum.duplicates+=call.duplicates;}
        std::vector<GuardAv> ranked;for(const auto& item:totals)if(item.second.inclusive)ranked.push_back(item.second);
        std::sort(ranked.begin(),ranked.end(),[](const GuardAv& a,const GuardAv& b){return a.inclusive!=b.inclusive?a.inclusive>b.inclusive:a.id<b.id;});
        d.topAvCount=static_cast<unsigned>(std::min(ranked.size(),d.topAvs.size()));
        for(unsigned i=0;i<d.topAvCount;++i){
            auto& top=d.topAvs[i];top=ranked[i];std::vector<GuardPhase> phases;
            for(const auto& call:avCalls)if(call.id==top.id)for(unsigned j=call.begin;j<call.begin+call.guards;++j){
                const auto& g=guards[j];auto found=std::find_if(phases.begin(),phases.end(),[&](const GuardPhase& p){return std::strcmp(p.origin,g.origin)==0&&std::strcmp(p.stage,g.stage)==0;});
                if(found==phases.end()){phases.push_back({g.phase,g.stage,g.origin,1,0});}else ++found->guards;
            }
            const auto most=std::max_element(phases.begin(),phases.end(),[](const GuardPhase& a,const GuardPhase& b){return a.guards<b.guards;});
            if(most!=phases.end()){top.origin=most->origin;top.stage=most->stage;}
        }
        for(const auto& g:registrations){
            auto first=d.guardPhases.begin(),last=first+d.guardPhaseCount;
            auto found=std::find_if(first,last,[&](const GuardPhase& p){return std::strcmp(p.phase,g.phase)==0&&std::strcmp(p.stage,g.stage)==0&&std::strcmp(p.origin,g.origin)==0;});
            if(found!=last){found->guards+=g.added;found->duplicates+=!g.added;}
            else if(d.guardPhaseCount<d.guardPhases.size())d.guardPhases[d.guardPhaseCount++]={g.phase,g.stage,g.origin,g.added?1u:0u,g.added?0u:1u};
            else d.otherPhaseGuards+=g.added;
        }
    }
    [[noreturn]] void changed(A a,const unsigned char* current,std::size_t n,const Guard* original=nullptr){
        auto& d=out.diagnostics;++d.dataChanges;d.failureSection=d.section;d.failureAddress=a;d.failureBytes=static_cast<unsigned>(n);d.win32=0;
        if(original){
            const A begin=std::max(a,original->address),end=std::min(a+n,original->address+original->data.size());
            std::size_t offset=0;bool mismatch=false;
            for(A at=begin;at<end;++at)if(current[at-a]!=original->data[at-original->address]){offset=static_cast<std::size_t>(at-original->address);mismatch=true;break;}
            const std::size_t sampleStart=original->data.size()<=16?0:std::min(offset,original->data.size()-16);
            d.guardFailureSampleBytes=static_cast<unsigned>(std::min<std::size_t>(16,original->data.size()-sampleStart));
            for(unsigned i=0;i<d.guardFailureSampleBytes;++i){d.guardFailureExpected[i]=original->data[sampleStart+i];d.guardFailureActual[i]=0;}
            for(A at=begin;at<end;++at){const auto index=static_cast<std::size_t>(at-original->address);if(index>=sampleStart&&index<sampleStart+d.guardFailureSampleBytes)d.guardFailureActual[index-sampleStart]=current[at-a];}
            d.guardFailureOffset=mismatch?static_cast<unsigned>(offset):0;
            d.guardFailureStage=original->stage;d.guardFailureOrigin=original->origin;
            d.guardFailureAvId=original->avCall==noAvCall?0:avCalls[original->avCall].id;
        }else{
            d.guardFailureSampleBytes=0;d.guardFailureOffset=0;d.guardFailureExpected.fill(0);d.guardFailureActual.fill(0);
            d.guardFailureOrigin=nullptr;failureStage();
        }
        for(const auto& g:guards)if(g.providerUses&&a<g.address+g.data.size()&&g.address<a+n){++d.providerCacheInvalidations;break;}
        throw Failure{Code::Changed};
    }
    ReadOnly::Result read(A a,void* buffer,std::size_t n) const noexcept override {
        auto failed=[&](unsigned error){auto& d=out.diagnostics;d.failureSection=d.section;d.failureAddress=a;d.failureBytes=static_cast<unsigned>(n);d.win32=error;out.error=error;failureStage();return ReadOnly::Result{0,error};};
        if(!ReadOnly::range(a,n))return failed(487);
        if(n>8192){out.diagnostics.limit=Limit::SingleRead;return failed(1816);}
        if(out.reads>=4096){out.diagnostics.limit=Limit::Calls;return failed(1816);}
        if(n>524288-out.bytes){out.diagnostics.limit=Limit::Bytes;return failed(1816);}
        ++out.reads;out.bytes+=static_cast<unsigned>(n);const auto r=source.read(a,buffer,n);
        if(r.error||r.bytes!=n){failed(r.error?r.error:299);}return r;
    }
    void bytes(A a,void* buffer,std::size_t n,bool guard=true){
        need(out.diagnostics.dataChanges==0,Code::Changed);
        const auto r=read(a,buffer,n);need(!(r.error==1816&&out.diagnostics.limit!=Limit::None),Code::Budget);need(!r.error&&r.bytes==n,Code::Read);
        if(guard){
            const auto phase=out.diagnostics.section,stage=avStage?avStage:phase,origin=activeAv==noAvCall?phase:avCalls[activeAv].origin;
            const auto* b=static_cast<unsigned char*>(buffer);auto found=occurrences.find({a,n});
            if(found!=occurrences.end()){
                auto& seen=found->second;const auto& original=guards[seen.index];
                if(std::memcmp(b,original.data.data(),n))changed(a,b,n,&original);
                registrations.push_back({a,static_cast<unsigned>(n),seen.index,phase,stage,origin,activeAv,seen.count++,false});
                ++out.diagnostics.duplicateGuards;++out.diagnostics.guardRequests;return;
            }

            for(const auto& original:guards){const A begin=std::max(a,original.address),end=std::min(a+n,original.address+original.data.size());
                if(begin<end&&std::memcmp(b+(begin-a),original.data.data()+(begin-original.address),static_cast<std::size_t>(end-begin)))changed(a,b,n,&original);
            }
            if(guards.size()>=1536){auto& d=out.diagnostics;d.limit=Limit::Guards;d.failureSection=d.section;d.failureAddress=a;d.failureBytes=static_cast<unsigned>(n);d.win32=1816;failureStage();throw Failure{Code::Budget};}
            const auto index=static_cast<unsigned>(guards.size());guards.push_back({a,{b,b+n},phase,stage,origin,activeAv,0});occurrences.emplace(std::make_pair(a,n),SeenGuard{index,1});
            registrations.push_back({a,static_cast<unsigned>(n),index,phase,stage,origin,activeAv,0,true});
            ++out.diagnostics.guardRequests;if(activeAv!=noAvCall)++avCalls[activeAv].self;
            out.diagnostics.guards=static_cast<unsigned>(guards.size());
        }
    }
    A provider(A a){
        need(out.diagnostics.dataChanges==0,Code::Changed);const auto found=occurrences.find({a,sizeof(A)});
        if(found!=occurrences.end()){
            auto& original=guards[found->second.index];++original.providerUses;++out.diagnostics.providerCacheHits;
            return at<A>(original.data.data(),0);
        }
        ++out.diagnostics.providerCacheMisses;const A value=get<A>(a);
        guards[occurrences.at({a,sizeof(A)}).index].providerUses=1;return value;
    }
    template<class T> T get(A a){T v{};bytes(a,&v,sizeof(v));return v;}
    template<std::size_t N> std::array<unsigned char,N> block(A a){std::array<unsigned char,N> b{};bytes(a,b.data(),N);return b;}
    template<std::size_t N> std::array<unsigned char,N> dynamicBlock(A a){
        std::array<unsigned char,N> b{};
        const auto r=read(a,b.data(),N);
        need(!(r.error==1816&&out.diagnostics.limit!=Limit::None),Code::Budget);
        need(!r.error&&r.bytes==N,Code::Read);
        ++out.diagnostics.volatileReads;return b;
    }
    template<std::size_t Stride,class F> void rows(A begin,std::size_t count,const F& visit){
        static_assert(Stride>0&&Stride<=8192);
        std::array<unsigned char,(8192/Stride)*Stride> buffer{};
        for(std::size_t first=0;first<count;){
            const auto n=std::min(count-first,buffer.size()/Stride);const A address=begin+first*Stride;
            bytes(address,buffer.data(),n*Stride);
            for(std::size_t i=0;i<n;++i)visit(buffer.data()+i*Stride,address+i*Stride);
            first+=n;
        }
    }
    void verify(){Section scope(out.diagnostics,"verification");need(out.diagnostics.dataChanges==0,Code::Changed);const unsigned before=out.reads;for(const auto& g:guards){std::vector<unsigned char> b(g.data.size());bytes(g.address,b.data(),b.size(),false);if(b!=g.data)changed(g.address,b.data(),b.size(),&g);}out.diagnostics.verificationReads=out.reads-before;}
};
std::string fixedText(Reads& r,A entry){
    std::array<A,8> seen{};
    for(unsigned depth=0;depth<seen.size();++depth){
        need(ptr(entry)&&std::find(seen.begin(),seen.begin()+depth,entry)==seen.begin()+depth,Code::BaseDamage,"fixed-string link invalid");
        seen[depth]=entry;const auto h=r.block<0x18>(entry);
        if(at<unsigned>(h.data(),8)&0x4000){entry=at<A>(h.data(),0x10);continue;}
        std::string text;
        for(unsigned offset=0;offset<512;offset+=16){
            const auto part=r.block<16>(entry+0x18+offset);
            for(unsigned char c:part){if(!c)return text;need(c<128,Code::BaseDamage,"fixed text is not ASCII");text.push_back(static_cast<char>(c));}
        }
        throw Failure{Code::BaseDamage,"fixed text exceeds explicit limit"};
    }
    throw Failure{Code::BaseDamage,"fixed-string link depth exceeded"};
}
struct CurveEvaluation {
    bool ready=false,notLoaded=false;
    float value=missing;
};
CurveEvaluation evaluateCurve(Reads& r,A base,A curve,float input){
    need(ptr(curve),Code::BaseDamage,"curve pointer invalid");
    const auto h=r.block<0x48>(curve);
    need(at<A>(h.data(),0)==base+Rva::r16c5ffd073f9&&h[0x26]==0x29&&at<unsigned>(h.data(),0x20)!=0,Code::BaseDamage,"curve form identity mismatch");
    need(h[0x40]==0,Code::BaseDamage,"curve override path is unresolved");
    auto path=fixedText(r,at<A>(h.data(),0x30));
    const auto prefix=fixedText(r,r.get<A>(base+Rva::raeb1ef0b3875));
    need(!path.empty()&&!prefix.empty(),Code::BaseDamage,"curve path/prefix empty");
    std::array<unsigned char,256> translate{};r.bytes(base+Rva::r3f1f7c4d6cc2,translate.data(),translate.size());
    need(path.size()>=prefix.size(),Code::BaseDamage,"curve path is outside resource prefix");
    for(std::size_t i=0;i<prefix.size();++i){
        const auto p=translate[static_cast<unsigned char>(path[i])],q=translate[static_cast<unsigned char>(prefix[i])];
        need(p&&p==q,Code::BaseDamage,"curve path prefix mismatch");
    }
    std::replace(path.begin(),path.end(),'/','\\');
    const auto slash=path.find_last_of('\\'),dot=path.find_last_of('.');
    need(slash!=std::string::npos&&dot!=std::string::npos&&dot>slash&&path.size()-dot-1<=4,Code::BaseDamage,"curve path shape mismatch");
    std::array<unsigned,256> crc{};r.bytes(base+Rva::r7520d6a18de0,crc.data(),sizeof(crc));
    auto hash=[&](const std::string& part){
        unsigned value=0;
        for(unsigned char c:part){const auto mapped=translate[c];need(mapped!=0,Code::BaseDamage,"curve path character unavailable");value=(value>>8)^crc[(value^mapped)&255];}
        return value;
    };
    const auto file=hash(path.substr(slash+1,dot-slash-1)),directory=hash(path.substr(0,slash));
    std::array<unsigned char,12> key{};std::memcpy(key.data(),&file,4);std::memcpy(key.data()+8,&directory,4);
    for(std::size_t i=dot+1;i<path.size();++i){const auto c=translate[static_cast<unsigned char>(path[i])];need(c!=0,Code::BaseDamage,"curve extension character unavailable");key[4+i-dot-1]=c;}

    const A manager=r.get<A>(base+Rva::rf4b86e30c29b);need(ptr(manager),Code::BaseDamage,"curve resource manager unavailable");
    const A owner=r.get<A>(manager+0x20);need(ptr(owner),Code::BaseDamage,"curve resource owner unavailable");
    const A table=owner+0x140;const auto th=r.block<0x28>(table);
    const A slots=at<A>(th.data(),8),count=at<A>(th.data(),16);
    need(ptr(slots)&&count&&count<=8192&&!(count&(count-1)),Code::BaseDamage,"curve resource table bounds invalid");
    A index=file&(count-1),entry=0;std::array<A,64> lookupSeen{};std::array<unsigned char,16> slot{};
    for(unsigned n=0;n<lookupSeen.size();++n){
        need(index<count&&std::find(lookupSeen.begin(),lookupSeen.begin()+n,index)==lookupSeen.begin()+n,Code::BaseDamage,"curve resource lookup invalid/cyclic");
        lookupSeen[n]=index;slot=r.block<16>(slots+index*16);
        const auto next=at<unsigned>(slot.data(),8);
        if(next==0xFFFFFFFF)return {false,true,missing};
        const A candidate=at<A>(slot.data(),0);need(ptr(candidate),Code::BaseDamage,"curve resource candidate invalid");
        if(r.block<12>(candidate)==key){entry=candidate;break;}
        index=next;
    }
    need(entry!=0,Code::BaseDamage,"curve resource lookup depth exceeded");
    const auto ch=r.block<32>(entry+0x20);
    const A begin=at<A>(ch.data(),0),end=at<A>(ch.data(),8),cap=at<A>(ch.data(),16);
    const float extent=at<float>(ch.data(),24);const bool repeat=ch[28]!=0;
    need(ptr(begin)&&end>begin&&cap>=end&&(end-begin)%16==0&&(end-begin)/16<=256&&std::isfinite(extent)&&extent>0,Code::BaseDamage,"curve segment vector invalid");
    const std::size_t segmentCount=static_cast<std::size_t>((end-begin)/16);
    std::array<unsigned char,4096> raw{};r.bytes(begin,raw.data(),segmentCount*16);
    std::array<CombatMath::Segment,256> segments{};float total=0;
    for(std::size_t i=0;i<segmentCount;++i){
        const auto* b=raw.data()+i*16;
        const float y0=at<float>(b,0),y1=at<float>(b,4),width=at<float>(b,8);
        const unsigned interpolation=at<unsigned>(b,12);
        need(std::isfinite(y0)&&std::isfinite(y1)&&std::isfinite(width)&&width>0&&interpolation<=2,Code::BaseDamage,"curve segment value/interpolation unsupported");
        segments[i]={y0,y1,width,interpolation};total+=width;
    }
    need(std::isfinite(total)&&std::fabs(total-extent)<0.0001f,Code::BaseDamage,"curve segment extent mismatch");
    const auto value=CombatMath::curveValue({segments.data(),segmentCount,extent,repeat},input);
    need(static_cast<bool>(value),Code::BaseDamage,"curve evaluation failed");
    return {true,false,value.value};
}
struct AvScope {
    Reads& r;unsigned index,startDuplicates;const char* previousStage;int exceptions;
    AvScope(Reads& reads,A actor,A avif,unsigned depth):r(reads),index(static_cast<unsigned>(reads.avCalls.size())),startDuplicates(reads.out.diagnostics.duplicateGuards),previousStage(reads.avStage),exceptions(std::uncaught_exceptions()){
        AvCall call{actor,avif,reads.activeAv==noAvCall?reads.out.diagnostics.section:reads.avCalls[reads.activeAv].origin};call.parent=reads.activeAv;call.depth=depth;call.begin=static_cast<unsigned>(reads.guards.size());
        reads.avCalls.push_back(call);reads.activeAv=index;reads.avStage="AVIF/owner identity";
    }
    ~AvScope(){auto& call=r.avCalls[index];call.guards=static_cast<unsigned>(r.guards.size())-call.begin;call.duplicates=r.out.diagnostics.duplicateGuards-startDuplicates;call.unwinding=std::uncaught_exceptions()>exceptions;r.activeAv=call.parent;r.avStage=previousStage;}
    void identify(unsigned id){r.avCalls[index].id=id;}
    void memo(unsigned id){identify(id);r.avCalls[index].memo=true;}
    void stage(const char* text){r.avStage=text;}
};
struct AvMemo {A actor,av;float value;unsigned id;};
struct SourceScaleProbe {
    float value=missing;
    Truth condition=Truth::Unknown;
    int selector=-1;
};
struct ResistanceProbe {
    float before=missing,after=missing,scale=missing;
    Truth gate=Truth::Unknown;
    ResistanceKind kind=ResistanceKind::Percentage;
    ArmorMode mode=ArmorMode::Percentage;
    ArmorParameters parameters{};
    Code code=Code::Ready;
    bool power=false,bypass=false,ep37Applied=false;
    float normalizedBlend=missing,normalizedSourceLevel=missing,normalizedTargetLevel=missing;
    float normalizedLevel=missing,normalizedMinimum=missing,normalizedMaximum=missing;
    ResistanceTrace trace{};
};
struct CurveMemo {
    bool valid=false;
    bool notLoaded=false;
    float value=missing;
    Code code=Code::BaseDamage;
};
struct LevelProbe {
    std::uint16_t instanceLevel=0,defaultLevel=0,typeLevel=0;
    Code code=Code::BaseDamage;
    bool instanceReady=false,defaultReady=false,typeReady=false;
};
struct Query;
std::vector<A> activeEffects(Query&);
struct Query {
    Reads& r;A base,source,target,weapon,instance;
    std::vector<AvMemo> memo;
    std::map<std::pair<A,unsigned>,CurveMemo> curves;
    std::map<A,ResistanceProbe> resistances;

    std::array<A,4> objects{source,weapon,target,0};
    std::array<unsigned,4> kinds{0,1,0,2};
    unsigned contextCount=3;
    A effectOwner=source;
    Ep36Trace* ep36Trace=nullptr;
    std::map<A,std::vector<A>> ep36OwnerEntries;
    const char* keywordReason="";
    A keywordUnknownSource=0,keywordUnknownMethod=0;
    Code keywordError=Code::Ready;
    const char* keywordFailure="";
    KeywordReplacement keywordReplacement{};
    void keywordUnknown(const char* reason,A sourceObject=0,A method=0) noexcept {if(!keywordReason[0]){keywordReason=reason;keywordUnknownSource=sourceObject;keywordUnknownMethod=method;}}
    bool image(A p){return p>=base&&p<base+imageSize;}
    void form(A p,A vt,unsigned char type){need(ptr(p),Code::Av);const auto h=r.block<0x28>(p);need(at<A>(h.data(),0)==base+vt&&h[0x26]==type,Code::Av);}
    float setting(A offset,const char* name,bool boolean=false){
        const auto h=r.block<24>(base+offset);const A text=at<A>(h.data(),16);need(image(text),Code::Context);
        std::vector<char> value(std::strlen(name)+1);r.bytes(text,value.data(),value.size());need(std::memcmp(value.data(),name,value.size())==0,Code::Context);
        const float v=boolean?static_cast<float>(h[0]):at<float>(h.data(),0);need(std::isfinite(v)&&(!boolean||h[0]<=1),Code::Context);return v;
    }
    DamageInputValue curveInput(A curve,unsigned level){
        DamageInputValue out{};
        if(!curve){out.value=0;out.state=DamageInputState::Ready;out.code=Code::Ready;return out;}
        const auto key=std::make_pair(curve,level);
        auto found=curves.find(key);CurveMemo curveMemo{};
        if(found!=curves.end())curveMemo=found->second;
        else {
            try{const auto evaluated=evaluateCurve(r,base,curve,static_cast<float>(level));curveMemo.value=evaluated.value;curveMemo.valid=evaluated.ready;curveMemo.notLoaded=evaluated.notLoaded;curveMemo.code=Code::Ready;}
            catch(const Failure& f){if(fatal(f))throw;curveMemo={};curveMemo.code=f.code;}
            curves.emplace(key,curveMemo);
        }
        out.value=curveMemo.valid?curveMemo.value:missing;
        out.state=curveMemo.valid||curveMemo.notLoaded?DamageInputState::Ready:DamageInputState::Unknown;
        out.code=curveMemo.valid?Code::Ready:curveMemo.code;
        out.curveUsed=curveMemo.valid;
        out.curveFallback=curveMemo.notLoaded;
        return out;
    }
    DamageInputValue qInput(A type){
        DamageInputValue out{};
        if(!type){out.code=Code::DamageType;return out;}
        try{
            const A avif=r.get<A>(type+0x48);
            if(!avif){out.value=0;out.state=DamageInputState::Ready;out.code=Code::Ready;out.observation=ActorValueInputState::NoAvif;return out;}
            out.value=av(source,avif);
            out.state=DamageInputState::Ready;out.code=Code::Ready;
            out.observation=out.value==0?ActorValueInputState::ReadZero:ActorValueInputState::ReadNonzero;
        }catch(const Failure& f){
            if(fatal(f))throw;
            out.value=missing;out.state=DamageInputState::Unknown;
            out.code=f.code==Code::Read?Code::Read:Code::Av;
            out.observation=ActorValueInputState::Unavailable;
        }
        return out;
    }
    Truth specialLevelEligibility(Code& error){
        error=Code::Ready;
        try{
            need(r.get<unsigned char>(source+0x26)==0xB9,Code::Context);
            const bool specialEnabled=(r.get<unsigned>(base+Rva::r06db4ded861f)&8)!=0;
            const A special=r.get<A>(base+Rva::r17533b795616);
            if(special)need(ptr(special),Code::Context,"special player-level override object unavailable");
            const bool specialMatches=specialEnabled&&special&&r.get<unsigned>(special+0x20)==r.get<unsigned>(weapon+0x20);
            const int kind=r.get<signed char>(weapon+0x3C3);
            return specialMatches||kind==10||kind==11?Truth::Accepted:Truth::Rejected;
        }catch(const Failure& f){
            if(fatal(f))throw;error=f.code==Code::Read?Code::Read:Code::Context;return Truth::Unknown;
        }
    }
    std::uint16_t playerLevel(Code& error){
        try{
            const A vt=r.get<A>(source);need(image(vt),Code::Context,"player vtable unavailable");
            need(r.get<A>(vt+0x8C8)==base+Rva::rc31a9875d7fe,Code::Context,"player level getter identity mismatch");
            const A avif=r.get<A>(base+Rva::r5982057c43f6+0x440);need(ptr(avif),Code::Context,"player level AVIF unavailable");
            const float value=av(source,avif);
            need(std::isfinite(value)&&value>=0&&value<=65535,Code::Context,"player level outside supported range");
            return static_cast<std::uint16_t>(std::trunc(value));
        }catch(const Failure& f){
            if(fatal(f))throw;error=f.code==Code::Read?Code::Read:Code::Context;return 0;
        }
    }
    LevelProbe levels(bool needed){
        LevelProbe out{};
        try{out.instanceLevel=r.get<std::uint16_t>(instance+0x180);out.instanceReady=true;}
        catch(const Failure& f){if(fatal(f))throw;out.code=f.code==Code::Read?Code::Read:Code::BaseDamage;}
        if(!needed){out.code=Code::Ready;return out;}
        try{
            need(r.get<unsigned char>(source+0x26)==0xB9,Code::Context,"unsupported level source");

            auto loadPlayer=[&]{
                Code error=Code::Ready;
                const auto player=playerLevel(error);
                need(error==Code::Ready,error,"player level unavailable");
                return player;
            };
            const auto targetType=target?r.get<unsigned char>(target+0x26):0;
            if(!target||targetType==0xB9){
                need(out.instanceReady,out.code,"weapon instance level unavailable");
                out.defaultLevel=out.instanceLevel;
                if(target&&out.instanceLevel!=0){
                    const auto normalize=r.get<unsigned char>(base+HudLayout::h0fdde487b9be);
                    need(normalize<=1,Code::Context,"PvP level setting is not boolean");
                    if(normalize){
                        const auto playerCap=r.get<std::int32_t>(base+HudLayout::h5bd1666ae4d1);
                        const auto weaponCap=r.get<std::int32_t>(base+Rva::re8c71ff47f99);
                        need(playerCap>=0&&weaponCap>=1&&weaponCap<=65535,Code::Context,"PvP level cap outside supported range");
                        const int delta=out.instanceLevel-std::min<int>(playerCap,loadPlayer());
                        out.defaultLevel=static_cast<std::uint16_t>(std::min(weaponCap,std::max(1,delta+weaponCap)));
                    }
                }
                out.defaultReady=true;
            }
            Code specialError=Code::Ready;
            const auto special=specialLevelEligibility(specialError);
            if(special==Truth::Unknown)throw Failure{specialError,"special player-level rule unresolved"};
            const auto player=special==Truth::Accepted?loadPlayer():std::uint16_t{0};
            if(!out.defaultReady){
                if(player){
                    out.defaultLevel=std::min<std::uint16_t>(player,r.get<std::uint16_t>(base+Rva::re8c71ff47f99));
                    if(out.defaultLevel==0){
                        need(out.instanceReady,out.code,"weapon instance level unavailable");
                        if(out.instanceLevel==0)out.defaultLevel=player;
                    }
                }
                out.defaultReady=true;
            }
            out.typeLevel=player?player:out.instanceLevel;
            out.typeReady=player!=0||out.instanceReady;
            out.code=out.defaultReady&&out.typeReady?Code::Ready:Code::BaseDamage;
        }catch(const Failure& f){
            if(fatal(f))throw;out.code=f.code==Code::Read?Code::Read:Code::BaseDamage;
        }
        return out;
    }
    Truth resistanceGate(Code& error){
        error=Code::Ready;
        auto one=[&](A offset){
            const unsigned char value=r.get<unsigned char>(base+offset+0x10);
            need(value<=1,Code::Resistance,"native boolean setting is not 0/1");
            return value?Truth::Accepted:Truth::Rejected;
        };
        try {
            const auto enabled=one(Rva::r9e83f41f5513);
            if(enabled==Truth::Rejected)return enabled;
            const auto firstType=r.get<unsigned char>(target+0x26);
            const auto secondType=r.get<unsigned char>(source+0x26);
            const bool lookupBypass=r.get<unsigned char>(base+Rva::r6bb3ba42e245)!=0;
            Truth secondEligibility=Truth::Accepted;
            if(!lookupBypass&&secondType!=0xB9){
                if(secondType!=0x55)secondEligibility=Truth::Rejected;
                else{
                    const A npc=r.get<A>(source+0xC0);
                    if(!npc)secondEligibility=Truth::Rejected;
                    else if(!r.get<A>(base+Rva::r4debfc0a855e))secondEligibility=Truth::Rejected;
                    else throw Failure{Code::Resistance,"resistance source eligibility is unresolved"};
                }
            }
            const auto levelRule=one(Rva::r6c402f90fc98);
            bool ownerPresent=false,boundsPresent=false;
            if(levelRule!=Truth::Accepted){
                ownerPresent=r.get<A>(target+0xC0)!=0;
                if(ownerPresent){
                    const auto bounds=r.block<4>(target+0x8C8);
                    boundsPresent=at<unsigned short>(bounds.data(),0)!=0&&at<unsigned short>(bounds.data(),2)!=0;
                }
            }
            CombatMath::SourceScaleGate gate{};
            gate.enabled=enabled;
            gate.sourceIsPlayer=firstType==0xB9;
            gate.targetPresent=source!=0;
            gate.targetIsPlayer=secondType==0xB9;
            gate.targetLookupBypass=lookupBypass;
            gate.targetEligibility=secondEligibility;
            gate.levelRuleEnabled=levelRule;
            gate.sourceOwnerPresent=ownerPresent;
            gate.sourceLevelBoundsPresent=boundsPresent;
            return CombatMath::nativeSourceScaleCondition(gate);
        }catch(const Failure& f){
            if(fatal(f))throw;error=f.code==Code::Read?Code::Read:Code::Resistance;return Truth::Unknown;
        }
    }
    float proximityBonus(){
        const float close=slot(source,Rva::r8402fefede6d),far=slot(source,Rva::r878c8c37e08f);if(close<=0&&far<=0)return 0.0f;
        const float nearLimit=setting(Rva::r49d59b7c280b,"fDistanceForCloseDamage"),farLimit=setting(Rva::rdc77346fbfee,"fDistanceForFarDamage");float d=missing;
        if(r.get<unsigned>(target+0x18)&0x820)d=r.get<float>(base+Rva::rae9ff3e7e444);
        else {
            const A sc=r.get<A>(source+0xA8),tc=r.get<A>(target+0xA8);need(ptr(sc)&&ptr(tc),Code::TargetState);
            const bool interior=(r.get<unsigned char>(sc+0x68)&1)||(r.get<unsigned char>(tc+0x68)&1);
            if(interior&&sc!=tc)d=r.get<float>(base+Rva::rae9ff3e7e444);
            else {
                need(interior||r.get<A>(sc+0x100)==r.get<A>(tc+0x100),Code::TargetState);

                const auto a=r.dynamicBlock<12>(source+0x70),b=r.dynamicBlock<12>(target+0x70);
                const float x=at<float>(a.data(),0)-at<float>(b.data(),0),y=at<float>(a.data(),4)-at<float>(b.data(),4),z=at<float>(a.data(),8)-at<float>(b.data(),8);
                d=std::sqrt((y*y+x*x)+z*z);
            }
        }
        need(std::isfinite(d),Code::TargetState);return d<=nearLimit?close*0.01f:(d>=farLimit?far*0.01f:0.0f);
    }
    A extraComponentAt(A container,unsigned id,const char* invalidReason){

        need(ptr(container),Code::Resistance,"extra-data container unavailable");
        const A bits=r.get<std::uint64_t>(container+0x20+static_cast<A>(id>>6)*8);
        if(((bits>>(id&63))&1)==0)return 0;
        const auto header=r.block<16>(container+8);const A begin=at<A>(header.data(),0),end=at<A>(header.data(),8);
        need((!begin&&end==begin)||(ptr(begin)&&end>=begin&&(end-begin)%16==0&&(end-begin)/16<=4096),Code::Resistance,invalidReason);
        A result=0;bool found=false;
        r.rows<16>(begin,static_cast<std::size_t>((end-begin)/16),[&](const unsigned char* row,A){
            if(at<unsigned short>(row,0)!=id)return;
            need(!found,Code::Resistance,"duplicate actor extra-data key");found=true;result=at<A>(row,8);
        });
        need(found,Code::Resistance,"extra-data key missing from complete vector");return result;
    }
    A extraComponent(A actor,unsigned id){
        const A root=r.get<A>(actor+0xA0);need(ptr(root),Code::Resistance,"actor extra-data root unavailable");
        return extraComponentAt(root+8,id,"actor extra-data vector invalid");
    }
    A aliasFormReference(unsigned formId,const char* reason){
        if(!formId||formId==0xFFFFFFFFu)return 0;

        const A table=r.get<A>(base+Rva::rb9dd4769a59d);need(ptr(table),Code::Resistance,reason);
        const auto handle=r.block<16>(table+static_cast<A>(formId&0x7FFFF)*16);
        if((at<unsigned>(handle.data(),0)&0xFFF80000u)!=((formId&0x7FF80000u)|0x80000000u))return 0;
        const A value=at<A>(handle.data(),8);if(!value)return 0;
        need(value>=0x10028&&ptr(value-0x28),Code::Resistance,reason);
        const A object=value-0x28;

        const unsigned objectIndex=r.get<unsigned>(object+0x38)>>1;
        return objectIndex==(formId&0x7FFFFu)?object:0;
    }
    unsigned nativeFormHash(unsigned formId){

        const auto table=r.block<256*4>(base+Rva::r7520d6a18de0);
        unsigned hash=0;
        for(unsigned i=0;i<4;++i){
            const unsigned byte=(formId>>(i*8))&0xFFu;
            hash=(hash>>8)^at<unsigned>(table.data(),static_cast<std::size_t>((hash^byte)&0xFFu)*4);
        }
        return hash;
    }
    A formObject(unsigned formId,const char* reason){

        if(!formId||formId==0xFFFFFFFFu)return 0;
        const A manager=r.get<A>(base+Rva::r8e39bd783bcb);if(!manager)return 0;
        need(ptr(manager),Code::Resistance,reason);
        const A buckets=r.get<A>(manager+0x18);
        const A capacity=r.get<A>(manager+0x20);
        if(!capacity)return 0;
        need(capacity<=0x100000&&(capacity&(capacity-1))==0&&ptr(buckets),Code::Resistance,"form manager map layout invalid");
        A index=nativeFormHash(formId)&(capacity-1);
        for(A steps=0;steps<capacity;++steps){
            const auto row=r.block<24>(buckets+index*24);
            const unsigned next=at<unsigned>(row.data(),0x10);
            if(next==0xFFFFFFFFu)return 0;
            if(at<unsigned>(row.data(),0)==formId){
                const A object=at<A>(row.data(),8);
                if(!object)return 0;
                need(ptr(object)&&image(r.get<A>(object)),Code::Resistance,reason);

                return object;
            }
            if(next==capacity)return 0;
            need(next<capacity,Code::Resistance,"form manager map link invalid");
            index=next;
        }
        need(false,Code::Resistance,"form manager map cycle");
        return 0;
    }
    A aliasOwner(A alias){
        const A vt=r.get<A>(alias);need(image(vt),Code::Resistance,"BGS alias vtable unavailable");
        const A ownerGetter=r.get<A>(vt+0x28);

        if(ownerGetter==base+Rva::rbad53c404f8b){
            need(vt==base+Rva::r1e2bd98fc9eb||vt==base+Rva::rdc35e52eaa7d,Code::Resistance,"BGSRefAlias identity mismatch");
            return r.get<A>(alias+0x58);
        }
        if(ownerGetter==base+Rva::r4adca659a7b0){
            need(vt==base+Rva::re0e1bb7a1319,Code::Resistance,"BGSLocAlias identity mismatch");
            return r.get<A>(alias+0x70);
        }
        need(false,Code::Resistance,"BGS alias owner getter is not modeled");
        return 0;
    }
    A aliasReferenceForm(A object,const char* reason){
        if(!object)return 0;
        need(ptr(object),Code::Resistance,reason);
        const A vt=r.get<A>(object);need(image(vt),Code::Resistance,"alias form vtable unavailable");
        const A referenceGetter=r.get<A>(vt+0x1B8);
        if(referenceGetter==base+Rva::r79a5ee3faf1f||referenceGetter==base+Rva::r141a96a945c6)return object;
        if(referenceGetter==base+Rva::r082a90ae02a3)return 0;
        need(false,Code::Resistance,"alias form reference getter is not modeled");
        return 0;
    }
    A aliasContextState(A alias){

        const A capacity=r.get<A>(base+Rva::r7107ddc06dfe);if(!capacity)return 0;
        need(capacity<=0x100000&&(capacity&(capacity-1))==0,Code::Resistance,"alias context map capacity invalid");
        const A buckets=r.get<A>(base+Rva::r6c282cec428e);need(ptr(buckets),Code::Resistance,"alias context map storage unavailable");
        A index=(alias>>3)&(capacity-1);
        for(A steps=0;steps<capacity;++steps){
            const auto row=r.block<24>(buckets+index*24);
            if(at<unsigned>(row.data(),0x10)==0xFFFFFFFFu)return 0;
            if(at<A>(row.data(),0)==alias)return at<A>(row.data(),8);
            index=at<unsigned>(row.data(),0x10);
            if(index==capacity)return 0;
            need(index<capacity,Code::Resistance,"alias context map link invalid");
        }
        need(false,Code::Resistance,"alias context map cycle");
        return 0;
    }
    bool aliasContextMatch(A state,A context,unsigned& aliasId){
        need(ptr(state),Code::Resistance,"alias active-context state unavailable");
        const auto header=r.block<20>(state);
        const A rows=at<A>(header.data(),0);const unsigned count=at<unsigned>(header.data(),0x10);
        need(count<=4096&&(!count||ptr(rows)),Code::Resistance,"alias active-context vector invalid");
        bool found=false;
        r.rows<16>(rows,count,[&](const unsigned char* row,A){
            if(found||at<A>(row,0)!=context)return;
            aliasId=at<unsigned>(row,8);found=true;
        });
        return found;
    }
    unsigned aliasMapIndex(A owner,unsigned aliasId){

        if(aliasId==0xFFFFFFFFu||aliasId==0xFFFFFFFEu)return 0xFFFFFFFFu;
        const A map=r.get<A>(owner+0x1A8);need(ptr(map),Code::Resistance,"alias owner map unavailable");
        const unsigned mask=r.get<unsigned>(map+0x224);
        const A indices=r.get<A>(map+0x218);
        const A entries=r.get<A>(map+0x88);
        need(mask<=0xFFFFu&&ptr(indices)&&ptr(entries),Code::Resistance,"alias owner map layout invalid");
        unsigned slotIndex=aliasId&mask;
        for(unsigned steps=0;steps<=mask;++steps){
            const unsigned slot=r.get<unsigned>(indices+static_cast<A>(slotIndex)*4);
            const unsigned entryIndex=slot>>16;
            if(entryIndex==0xFFFFu)return 0xFFFFFFFFu;
            const A entry=r.get<A>(entries+static_cast<A>(entryIndex)*8);
            need(ptr(entry),Code::Resistance,"alias owner map entry unavailable");
            if(r.get<unsigned>(entry+0x18)==aliasId)return entryIndex;
            slotIndex=slot&0xFFFF;
            if(slotIndex==0xFFFFu)return 0xFFFFFFFFu;
            need(slotIndex<=mask,Code::Resistance,"alias owner map link invalid");
        }
        need(false,Code::Resistance,"alias owner map cycle");
        return 0xFFFFFFFFu;
    }
    unsigned ownerAliasFormId(A owner,unsigned aliasId){

        const unsigned index=aliasMapIndex(owner,aliasId);
        if(index==0xFFFFFFFFu)return 0xFFFFFFFFu;
        const A rows=r.get<A>(owner+0x188);need(ptr(rows),Code::Resistance,"alias owner rows unavailable");
        const A row=rows+static_cast<A>(index)*0x30;
        if(!r.get<unsigned>(row+0x20))return 0xFFFFFFFFu;
        const int header=r.get<int>(row);
        const auto offset=r.get<unsigned short>(row+6);
        A data=row+offset;
        if(header>=0){data=r.get<A>(data);need(ptr(data),Code::Resistance,"alias owner row data unavailable");}
        return r.get<unsigned>(data);
    }
    A aliasContext(){
        const A current=r.get<A>(base+Rva::r85f382ffbc70);if(!current)return 0;
        need(ptr(current),Code::Resistance,"current alias context object unavailable");
        return r.get<unsigned char>(current+0x26)==4?current:A{0};
    }
    A actorAlias85(A actor,A context){
        const A component=extraComponent(actor,0x85);if(!component)return 0;

        need(image(r.get<A>(component)),Code::Resistance,"0x85 ExtraAliasInstanceArray vtable unavailable");
        const A begin=r.get<A>(component+8);const unsigned count=r.get<unsigned>(component+0x18);
        need(count<=4096&&(!count||ptr(begin)),Code::Resistance,"0x85 alias instance vector invalid");
        A result=0;
        r.rows<24>(begin,count,[&](const unsigned char* row,A){
            if(result)return;
            const A alias=at<A>(row,8);if(!alias)return;
            const A state=aliasContextState(alias);
            if(!state)return;
            unsigned aliasId=0xFFFFFFFFu;
            if(!aliasContextMatch(state,context,aliasId))return;
            const A owner=aliasOwner(alias);
            need(ptr(owner),Code::Resistance,"BGS alias owner unavailable");
            const unsigned formId=ownerAliasFormId(owner,aliasId);
            if(formId!=0xFFFFFFFFu)result=aliasFormReference(formId,"alias target reference handle invalid");
        });
        return result;
    }
    A actorAlias4E(A actor,A context){
        const A component=extraComponent(actor,0x4E);if(!component)return 0;

        need(image(r.get<A>(component)),Code::Resistance,"0x4E ExtraLocationRefType vtable unavailable");
        const A vectorBase=component+0x10;
        const int header=r.get<int>(vectorBase);
        const auto offset=r.get<unsigned short>(vectorBase+6);
        A rows=vectorBase+offset;
        if(header>=0){rows=r.get<A>(rows);need(ptr(rows),Code::Resistance,"0x4E alias vector data unavailable");}
        const unsigned count=r.get<unsigned>(component+0x30);
        need(count<=4096&&(!count||ptr(rows)),Code::Resistance,"0x4E alias vector invalid");
        const A specialA=r.get<A>(base+Rva::r3a483e4aeb8c),specialB=r.get<A>(base+Rva::r06db14a72329);
        A result=0;bool matched=false;
        r.rows<16>(rows,count,[&](const unsigned char* row,A){
            if(matched||at<A>(row,0)!=context)return;matched=true;

            const bool ordinary=r.get<unsigned char>(component+0x40)==0&&
                (!specialA||context!=specialA)&&(!specialB||context!=specialB);
            if(ordinary)
                result=aliasFormReference(at<unsigned>(row,8),"0x4E alias reference handle invalid");
            else
                result=aliasReferenceForm(formObject(at<unsigned>(row,8),"0x4E special alias form unavailable"),
                    "0x4E special alias form reference invalid");
        });
        return result;
    }
    A actorAlias(A actor,A context){
        const A alias85=actorAlias85(actor,context);if(alias85)return alias85;
        return actorAlias4E(actor,context);
    }
    std::uint16_t actorLevel(A actor,unsigned depth,std::vector<A>& chain){
        need(depth<8,Code::Resistance,"alias level recursion depth exceeded");
        for(A seen:chain)need(seen!=actor,Code::Resistance,"alias level cycle");
        chain.push_back(actor);
        const A vt=r.get<A>(actor);need(image(vt),Code::Resistance,"actor level vtable unavailable");
        const A getter=r.get<A>(vt+0x8C8);
        if(getter==base+Rva::rc31a9875d7fe){
            const A avif=r.get<A>(base+Rva::r5982057c43f6+0x440);need(ptr(avif),Code::Resistance,"player level AVIF unavailable");
            const float value=av(actor,avif);
            need(std::isfinite(value)&&value>=0&&value<=65535,Code::Resistance,"player level outside supported range");
            chain.pop_back();return static_cast<std::uint16_t>(std::trunc(value));
        }
        need(getter==base+Rva::r96735e13beb8,Code::Resistance,"target or alias level getter identity mismatch");
        const A manager=r.get<A>(base+Rva::r4debfc0a855e);
        if(manager){
            const A alias=actorAlias(actor,aliasContext());
            if(alias){
                const auto level=actorLevel(alias,depth+1,chain);
                chain.pop_back();return level;
            }
        }
        const A baseObject=r.get<A>(actor+0xC0);
        const auto level=baseObject?r.get<std::uint16_t>(baseObject+0x9E):std::uint16_t{1};
        chain.pop_back();return level;
    }
    std::uint16_t normalizedTargetLevel(){
        std::vector<A> chain;return actorLevel(target,0,chain);
    }
    float normalizedEp208(A actor,float level){
        need(actor,Code::Resistance,"normalized EP208 actor unavailable");
        const unsigned contexts=r.get<unsigned char>(base+Rva::r6a0dbf562da1+208*32ULL+8);
        need(contexts<=1,Code::Resistance,"normalized EP208 context count is unsupported");
        objects={actor,0,0,0};kinds={0,2,2,2};contextCount=contexts;effectOwner=actor;
        const auto entries=effects(208,"Mod NPC Normalized Level",nullptr,true,actor);
        const auto folded=CombatMath::predictEntryPoint(level,entries.rows.data(),entries.count,true);
        need(static_cast<bool>(folded),Code::Resistance,"normalized EP208 fold unresolved");
        return folded.value;
    }
    unsigned normalizedResistanceLevel(ResistanceProbe& value){

        const float blend=r.get<float>(base+Rva::rb342584ebb86+0x10);
        need(std::isfinite(blend),Code::Resistance,"normalized-level blend nonfinite");value.normalizedBlend=blend;
        Code levelError=Code::Ready;
        const unsigned sourceLevel=playerLevel(levelError);need(levelError==Code::Ready&&r.get<unsigned char>(source+0x26)==0xB9,Code::Resistance,"normalized source level unavailable");value.normalizedSourceLevel=static_cast<float>(sourceLevel);
        const unsigned targetLevel=normalizedTargetLevel();value.normalizedTargetLevel=static_cast<float>(targetLevel);
        const float scaled=(static_cast<float>(sourceLevel)-static_cast<float>(targetLevel))*blend;
        need(std::isfinite(scaled)&&scaled>static_cast<float>(std::numeric_limits<int>::min())&&scaled<static_cast<float>(std::numeric_limits<int>::max()),Code::Resistance,"normalized-level interpolation outside int32");
        const int delta=static_cast<int>(std::trunc(scaled));
        const long long interpolated=static_cast<long long>(targetLevel)+delta;
        need(interpolated>=std::numeric_limits<int>::min()&&interpolated<=std::numeric_limits<int>::max(),Code::Resistance,"normalized-level addition overflow");
        float levelValue=static_cast<float>(interpolated);
        levelValue=normalizedEp208(target,levelValue);
        levelValue=normalizedEp208(source,levelValue);
        need(std::isfinite(levelValue)&&levelValue>static_cast<float>(std::numeric_limits<int>::min())&&
             levelValue<static_cast<float>(std::numeric_limits<int>::max()),Code::Resistance,"normalized EP208 result outside int32");
        int level=static_cast<int>(std::trunc(levelValue));
        value.normalizedLevel=levelValue;
        const auto bounds=r.block<4>(target+0x8C8);const unsigned maximum=at<unsigned short>(bounds.data(),0),minimum=at<unsigned short>(bounds.data(),2);
        value.normalizedMaximum=static_cast<float>(maximum);value.normalizedMinimum=static_cast<float>(minimum);
        if(maximum&&minimum){if(level>static_cast<int>(maximum))level=static_cast<int>(maximum);else if(level<static_cast<int>(minimum))level=static_cast<int>(minimum);}
        if(level>65535)level=65535;else if(level<0)level=0;
        value.normalizedLevel=static_cast<float>(level);return static_cast<unsigned>(level);
    }
    float templateResistance(A wrapper,A avif,unsigned level){
        need(ptr(wrapper),Code::Resistance,"resistance template wrapper unavailable");
        const A table=r.get<A>(wrapper+8);if(!table)return 0;need(ptr(table),Code::Resistance);
        const auto h=r.block<20>(table);const A rows=at<A>(h.data(),0);const unsigned count=at<unsigned>(h.data(),16);
        need(count<=128&&(!count||ptr(rows)),Code::Resistance,"resistance template vector invalid");
        bool found=false;float value=0;
        r.rows<24>(rows,count,[&](const unsigned char* row,A){
            if(at<A>(row,0)!=avif)return;
            need(!found,Code::Resistance,"duplicate resistance template AVIF");
            found=true;const float seed=at<float>(row,8);need(std::isfinite(seed),Code::Resistance,"resistance template seed nonfinite");
            const A curve=at<A>(row,16);
            if(!curve){value=seed;return;}
            const auto evaluated=curveInput(curve,level);
            need(evaluated.state==DamageInputState::Ready,Code::Resistance,"resistance template CURV unresolved");

            value=evaluated.curveUsed?evaluated.value:seed;
        });
        return value;
    }
    float matchingEffectResistance(A avif,unsigned level,float templates,ResistanceTrace& trace){
        const auto effects=activeEffects(*this);float total=0;
        for(A effect:effects){
            if(!effect)continue;need(ptr(effect),Code::Resistance);
            auto& identity=trace.matchingEffect;identity={};identity.effect=effect;identity.expectedFormType=mgefFormType;identity.captured=true;

            identity.effectVtable=r.get<A>(effect);
            need(image(identity.effectVtable),Code::Resistance,"active effect vtable unavailable");

            const A item=r.get<A>(effect+0x40);identity.item=item;if(!item)continue;need(ptr(item),Code::Resistance);const A magic=r.get<A>(item+0x68);
            identity.magic=magic;if(!magic)continue;need(ptr(magic),Code::Resistance);const auto mh=r.block<0x130>(magic);

            identity.magicVtable=at<A>(mh.data(),0);
            identity.formId=at<std::uint32_t>(mh.data(),0x20);
            identity.formType=mh[0x26];
            need(image(identity.magicVtable),Code::Resistance,"active MGEF vtable unavailable");
            need(identity.formType==mgefFormType,Code::Resistance,"active MGEF form type mismatch");
            const bool primary=at<A>(mh.data(),0x108)==avif,secondary=at<A>(mh.data(),0x128)==avif;
            identity.primary=primary;identity.secondary=secondary;
            if(!primary&&!secondary)continue;

            const auto ih=r.block<0x90>(item);
            const bool scaleTemplates=(ih[0x80]&2)!=0;
            const unsigned flags=at<unsigned>(mh.data(),0x98);float magnitude=at<float>(ih.data(),0x5C);
            const A global=at<A>(ih.data(),0x88),actorValue=at<A>(ih.data(),0x78),curve=at<A>(ih.data(),0x70);
            if(flags&0x400){
                magnitude=0;
            }else{
                if(global){
                    need(ptr(global),Code::Resistance,"matching effect global unavailable");
                    magnitude=r.get<float>(global+0x30);
                }else if(actorValue){
                    need(ptr(actorValue),Code::Resistance,"matching effect actor value unavailable");
                    magnitude=r.get<float>(actorValue+0x1F8);
                }
                if(curve&&(at<unsigned>(mh.data(),0x18)&8)){

                    const unsigned curveLevel=(ih[0x80]&1)?level:std::max(1u,level);
                    const auto evaluated=curveInput(curve,curveLevel);
                    need(evaluated.state==DamageInputState::Ready,Code::Resistance,"matching resistance effect CURV unresolved");
                    if(evaluated.curveUsed)magnitude=evaluated.value;
                }
            }
            need(std::isfinite(magnitude),Code::Resistance,"matching resistance effect magnitude nonfinite");
            if(scaleTemplates)magnitude*=templates;
            total+=(flags&4)?-magnitude:magnitude;
            need(std::isfinite(total),Code::Resistance,"matching resistance effect aggregate nonfinite");
        }
        return total;
    }
    struct ItemHealth {
        float condition=-1;
        bool broken=false;
    };
    ItemHealth itemHealth(A item){
        ItemHealth out{};
        const auto h=r.block<16>(item+0x10);
        const A begin=at<A>(h.data(),0),end=at<A>(h.data(),8);
        need((begin==end)||(ptr(begin)&&end>begin&&(end-begin)%16==0&&(end-begin)/16<=1024),
            Code::Resistance,"item stack vector invalid");
        const auto count=static_cast<std::size_t>((end-begin)/16);
        bool conditionRead=false;
        r.rows<16>(begin,count,[&](const unsigned char* row,A){
            const A stack=at<A>(row,0);if(!stack)return;
            const A health=extraComponentAt(stack+8,0x24,"item health ExtraData vector invalid");
            if(!health)return;
            const float value=r.get<float>(health+8);need(std::isfinite(value),Code::Resistance,"item health nonfinite");
            if(value<=0)out.broken=true;
            if(!conditionRead&&value!=-1){out.condition=value;conditionRead=true;}
        });
        return out;
    }
    Truth armorKeyword(A baseForm,A instanceData,A keyword){
        if(!keyword)return Truth::Rejected;
        A component=baseForm+0x1F8;
        if(instanceData){
            need(ptr(instanceData),Code::Resistance,"ARMO instance keyword source unavailable");
            const A vt=r.get<A>(instanceData);need(image(vt),Code::Resistance,"ARMO instance keyword vtable unavailable");
            const A method=r.get<A>(vt+8);
            if(method==base+Rva::rdc9a770db9f2){

            }else if(method==base+Rva::recdb46195687){
                const A selected=r.get<A>(instanceData+0xA0);if(selected)component=selected;
            }else if(method==base+Rva::rfce38180fe12){
                const A selected=r.get<A>(instanceData+0x28);if(selected)component=selected;
            }else{
                need(false,Code::Resistance,"ARMO instance keyword getter unresolved");
            }
        }
        return keywordForm(component,keyword);
    }
    float armorConditionBonus(A baseForm,A instanceData,float health){
        if(!r.get<unsigned char>(base+Rva::rfafdaaa230ac))return 0;
        A minimumSetting=r.get<A>(base+Rva::r2325d08e9907),maximumSetting=r.get<A>(base+Rva::r6b06f300eab4);
        float minimum=1,range=1;
        if(minimumSetting&&maximumSetting){
            need(ptr(minimumSetting)&&ptr(maximumSetting),Code::Resistance,"armor condition setting unavailable");
            minimum=r.get<float>(minimumSetting+8);
            const float maximum=r.get<float>(maximumSetting+8);
            need(std::isfinite(minimum)&&std::isfinite(maximum),Code::Resistance,"armor condition setting nonfinite");
            if(maximum-minimum!=0)range=maximum-minimum;
            else minimum=1;
        }
        const float maximumBonus=r.get<float>(base+Rva::r18e2e3f651f2);
        need(std::isfinite(maximumBonus),Code::Resistance,"armor condition maximum nonfinite");
        float value=((health-minimum)/range)*(maximumBonus-1.0f)+1.0f;
        need(std::isfinite(value),Code::Resistance,"armor condition bonus nonfinite");
        const A keyword=r.get<A>(base+Rva::r1e7dd72ace67);
        if(keyword){
            const auto matches=armorKeyword(baseForm,instanceData,keyword);
            if(matches==Truth::Unknown)throw Failure{Code::Resistance,"ARMO condition keyword unresolved"};
            if(matches==Truth::Accepted)value*=2;
        }
        return std::max(value,0.0f);
    }
    unsigned armorEntryPoint85Candidates(){
        const A holder=r.get<A>(target+0x748);if(!holder)throw Failure{Code::Resistance,"target EP owner unavailable"};
        need(ptr(holder),Code::Resistance,"target EP owner unavailable");
        const A owner=r.get<A>(holder+8);if(!owner)throw Failure{Code::Resistance,"target EP table owner unavailable"};
        need(ptr(owner),Code::Resistance,"target EP table owner unavailable");
        const A table=r.get<A>(owner+0x440);if(!table)return 0;
        need(ptr(table),Code::Resistance,"target EP table unavailable");
        const auto h=r.block<24>(table+85*24ULL);
        const unsigned count=at<unsigned>(h.data(),16);
        need(count<=4096,Code::Resistance,"EP85 candidate count invalid");
        return count;
    }
    Truth equipmentEarlyBypass(ResistanceEquipmentTrace& trace){
        const unsigned char type=r.get<unsigned char>(target+0x26);
        if(type!=0x55&&type!=0xB9)return Truth::Rejected;
        Truth result=Truth::Rejected;
        const A bypassKeyword=r.get<A>(base+Rva::rbdfe0170a8d6);trace.bypassKeyword=bypassKeyword;
        if(bypassKeyword&&r.get<unsigned char>(bypassKeyword+0x26)==4){
            objects[0]=target;kinds[0]=0;
            const auto found=keyword(0,bypassKeyword);
            if(found==Truth::Accepted)return Truth::Accepted;
            if(found==Truth::Unknown)result=Truth::Unknown;
        }
        const A aliasManager=r.get<A>(base+Rva::r4debfc0a855e);trace.aliasManager=aliasManager;
        if(aliasManager){
            need(ptr(aliasManager),Code::Resistance,"target actor map unavailable");
            const A npc=r.get<A>(target+0xC0);if(!npc){trace.aliasMapResult=1;return result;}
            need(ptr(npc),Code::Resistance,"target base NPC unavailable");
            const unsigned formId=r.get<unsigned>(npc+0x20);
            const A capacity=r.get<A>(aliasManager+0x30);
            trace.aliasMapFormId=formId;trace.aliasMapCapacity=capacity;
            if(!capacity){trace.aliasMapResult=1;return result;}
            if(capacity>0x100000){trace.aliasMapResult=3;throw Failure{Code::Resistance,"target actor map capacity invalid"};}
            const A buckets=r.get<A>(aliasManager+0x28);
            if(!ptr(buckets)){trace.aliasMapResult=3;throw Failure{Code::Resistance,"target actor map buckets unavailable"};}
            trace.aliasMapBuckets=buckets;
            unsigned long long hash=0xCBF29CE484222325ULL;
            for(unsigned i=0;i<4;++i){hash^=static_cast<unsigned char>(formId>>(i*8));hash*=0x100000001B3ULL;}
            A index=hash&(capacity-1);
            trace.aliasMapHash=hash;trace.aliasMapStart=static_cast<unsigned>(index);
            for(A steps=0;steps<capacity;++steps){
                ++trace.aliasMapVisited;
                const auto bucket=r.block<0x28>(buckets+index*0x28);
                const unsigned next=at<unsigned>(bucket.data(),0x20);
                if(next==0xFFFFFFFFu){trace.aliasMapResult=1;return result;}
                if(at<unsigned>(bucket.data(),0)==formId){trace.aliasMapResult=2;return Truth::Accepted;}
                if(next==capacity){trace.aliasMapResult=1;return result;}
                if(next>=capacity){trace.aliasMapResult=3;throw Failure{Code::Resistance,"target actor map chain invalid"};}
                index=next;
            }
            trace.aliasMapResult=4;
            throw Failure{Code::Resistance,"target actor map cycle"};
        }
        const A list=r.get<A>(base+Rva::r948ecfc7337f);trace.keywordList=list;
        if(!list)return result;
        need(ptr(list),Code::Resistance,"equipment bypass keyword list unavailable");
        const A begin=r.get<A>(list+0x88),countValue=r.get<unsigned>(list+0x98);
        trace.keywordListCount=static_cast<unsigned>(countValue);
        need(countValue<=1024&&(!countValue||ptr(begin)),Code::Resistance,"equipment bypass keyword list invalid");
        for(unsigned i=0;i<countValue;++i){
            const A itemKeyword=r.get<A>(begin+i*8ULL);
            if(!itemKeyword||r.get<unsigned char>(itemKeyword+0x26)!=4)continue;
            objects[0]=target;kinds[0]=0;
            const auto found=keyword(0,itemKeyword);
            if(found==Truth::Accepted)return Truth::Accepted;
            if(found==Truth::Unknown)result=Truth::Unknown;
        }
        return result;
    }
    float equipmentResistanceContribution(A avif,unsigned level,ResistanceTrace& trace){
        Section scope(r.out.diagnostics,"ARMO equipment");
        auto& equipment=trace.equipment;equipment={};equipment.captured=true;equipment.targetScale=1;
        r.out.diagnostics.section="ARMO inventory root";
        const A inventory=r.get<A>(target+0x80);equipment.inventory=inventory;
        if(!inventory)return 0;
        need(ptr(inventory),Code::Resistance,"target inventory unavailable");
        equipment.inventoryVtable=r.get<A>(inventory);
        need(equipment.inventoryVtable==base+Rva::r54ecb8144bcb,Code::Resistance,"target inventory identity unavailable");
        r.out.diagnostics.section="ARMO early bypass";
        const auto bypass=equipmentEarlyBypass(equipment);
        if(bypass==Truth::Unknown){equipment.bypass=2;throw Failure{Code::Resistance,"early bypass unresolved"};}
        if(bypass==Truth::Accepted){equipment.bypass=1;return 0;}
        equipment.bypass=0;

        r.out.diagnostics.section="ARMO target scale";
        equipment.targetScaleAvif=r.get<A>(base+Rva::r5982057c43f6+0x38);
        need(equipment.targetScaleAvif,Code::Resistance,"equipment target scale AVIF unavailable");
        equipment.targetScale=av(target,equipment.targetScaleAvif);
        need(std::isfinite(equipment.targetScale),Code::Resistance,"equipment target scale nonfinite");
        if(equipment.targetScale==0){equipment.targetScale=1;equipment.targetScaleDefaulted=true;}

        r.out.diagnostics.section="ARMO inventory vector";
        const auto h=r.block<24>(inventory+0x60);
        equipment.begin=at<A>(h.data(),0);equipment.end=at<A>(h.data(),8);equipment.capacity=at<A>(h.data(),16);
        if(equipment.begin==equipment.end){equipment.empty=true;return 0;}
        need(equipment.end>equipment.begin&&ptr(equipment.begin)&&
             (equipment.end-equipment.begin)%0x38==0&&(equipment.end-equipment.begin)/0x38<=4096,
            Code::Resistance,"target inventory vector invalid");
        equipment.observed=static_cast<unsigned>((equipment.end-equipment.begin)/0x38);

        float total=0;std::vector<A> visited;

        for(A row=equipment.begin;row<equipment.end;row+=0x38){
            r.out.diagnostics.section="ARMO item header";
            const A item=row;
            need(ptr(item),Code::Resistance,"target inventory item unavailable");

            const A baseForm=r.get<A>(item);
            if(!baseForm)continue;
            need(ptr(baseForm),Code::Resistance,"target inventory base form unavailable");
            const auto fh=r.block<0x28>(baseForm);
            need(image(at<A>(fh.data(),0)),Code::Resistance,"target inventory form identity unavailable");
            ResistanceEquipmentItemTrace itemTrace{};
            itemTrace.item=item;itemTrace.base=baseForm;itemTrace.formId=at<unsigned>(fh.data(),0x20);
            itemTrace.formType=fh[0x26];itemTrace.visitMask=r.get<unsigned>(row+0x28);
            auto* saved=equipment.itemCount<equipment.items.size()?&equipment.items[equipment.itemCount++]:nullptr;
            if(!saved)equipment.itemsTruncated=true;
            if(saved)*saved=itemTrace;
            auto update=[&](const ResistanceEquipmentItemTrace& value){if(saved)*saved=value;};

            if((itemTrace.visitMask&7)==0){update(itemTrace);continue;}
            r.out.diagnostics.section="ARMO item health";
            const auto health=itemHealth(item);itemTrace.condition=health.condition;itemTrace.broken=health.broken;
            if(health.broken){update(itemTrace);continue;}
            if(itemTrace.formType!=0x2A){update(itemTrace);continue;}
            itemTrace.selected=true;update(itemTrace);++equipment.selected;
            if(std::find(visited.begin(),visited.end(),baseForm)!=visited.end()){
                itemTrace.duplicate=true;update(itemTrace);continue;
            }
            r.out.diagnostics.section="ARMO effective data";
            const A instanceData=r.get<A>(item+8);itemTrace.instance=instanceData;
            const A data=instanceData?instanceData:baseForm+0x290;itemTrace.data=data;
            need(ptr(data),Code::Resistance,"ARMO effective data unavailable");
            const A table=r.get<A>(data+0x58);
            if(table){
                r.out.diagnostics.section="ARMO resistance rows";
                need(ptr(table),Code::Resistance,"ARMO resistance table unavailable");
                const auto th=r.block<20>(table);
                const A rows=at<A>(th.data(),0);const unsigned count=at<unsigned>(th.data(),16);
                itemTrace.rowCount=count;
                need(count<=512&&(!count||ptr(rows)),Code::Resistance,"ARMO resistance table invalid");
                r.rows<24>(rows,count,[&](const unsigned char* entry,A){
                    const A type=at<A>(entry,0);if(!type)return;
                    need(ptr(type),Code::Resistance,"ARMO resistance damage type unavailable");
                    if(r.get<A>(type+0x38)!=avif)return;
                    const std::uint32_t rawValue=at<std::uint32_t>(entry,8);
                    float value=static_cast<float>(rawValue);itemTrace.rawValue+=value;
                    const A curve=at<A>(entry,16);
                    if(curve){
                        const auto evaluated=curveInput(curve,level);
                        need(evaluated.state==DamageInputState::Ready,Code::Resistance,"ARMO resistance CURV unresolved");
                        if(evaluated.curveUsed){
                            const float truncated=nativeTruncateInteger(evaluated.value);
                            need(std::isfinite(truncated),Code::Resistance,"ARMO resistance CURV outside integer range");
                            value=static_cast<float>(static_cast<std::uint32_t>(static_cast<std::int64_t>(truncated)));
                            itemTrace.curve=curve;itemTrace.curveUsed=true;
                        }
                    }
                    itemTrace.effectiveValue+=value;++itemTrace.matchingRows;
                });
            }
            r.out.diagnostics.section="ARMO condition";
            const float healthInput=std::max(health.condition,1.0f);
            itemTrace.conditionBonus=armorConditionBonus(baseForm,instanceData,healthInput);
            itemTrace.scaledValue=(itemTrace.conditionBonus+itemTrace.effectiveValue)*equipment.targetScale;
            need(std::isfinite(itemTrace.scaledValue),Code::Resistance,"ARMO equipment contribution nonfinite");
            const float rounded=nativeTruncateInteger(itemTrace.scaledValue);
            need(std::isfinite(rounded),Code::Resistance,"ARMO equipment contribution outside integer range");
            itemTrace.roundedValue=rounded;
            if(itemTrace.roundedValue-itemTrace.scaledValue<0)itemTrace.roundedValue+=1;
            total+=itemTrace.roundedValue;need(std::isfinite(total),Code::Resistance,"ARMO equipment total nonfinite");
            visited.push_back(baseForm);update(itemTrace);

            r.out.diagnostics.section="ARMO EP85";
            equipment.ep85Candidates=armorEntryPoint85Candidates();
            if(equipment.ep85Candidates)
                throw Failure{Code::Resistance,"ARMO equipment EP85 candidate requires native fold"};
        }
        return total;
    }
    float selectedScale(int* selector=nullptr){
        const auto controller=r.block<0x48>(base+Rva::r677b902bbdb8);const A vt=at<A>(controller.data(),0);
        need(vt==base+Rva::r5f4e7de85ca7,Code::SourceScale,"source-scale controller vtable mismatch");
        need(r.get<A>(vt+0x48)==base+Rva::rb45dd6d83985,Code::SourceScale,"source-scale fallback getter mismatch");
        const int value=at<int>(controller.data(),0x44);if(selector)*selector=value;
        if(controller[0x3C]!=0&&r.get<A>(base+Rva::r5d6ad1a9e729))
            throw Failure{Code::SourceScale,"cached selector validation is unresolved"};
        A wrapper=0;
        switch(value){
        case 0:wrapper=base+Rva::r4b945046f977;break;
        case 2:wrapper=base+Rva::r73f30fcc3c1d;break;
        case 3:wrapper=base+Rva::rc11759fe4ca5;break;
        case 4:wrapper=base+Rva::rc49ab8cf27bc;break;
        default:break;
        }
        const float scale=wrapper?r.get<float>(wrapper+0x10):r.get<float>(base+Rva::r9bd4c9a851c8);
        need(std::isfinite(scale),Code::SourceScale,"nonfinite source-scale value");
        const auto factor=CombatMath::nativeSourceScale({Truth::Accepted,Truth::Accepted,scale});
        need(static_cast<bool>(factor),Code::SourceScale,"source-scale selection unresolved");return factor.value;
    }
    Truth unarmedInjectionGate(Code& code){
        code=Code::Ready;
        try{
            need(r.get<unsigned char>(source+0x26)==0x55||r.get<unsigned char>(source+0x26)==0xB9,Code::Context);
            const A keyword=r.get<A>(base+Rva::r53483c3b1a88);
            if(!keyword)return Truth::Rejected;
            need(r.get<unsigned char>(keyword+0x26)==4,Code::Context,"unarmed keyword identity mismatch");
            A component=weapon+0x1A8;
            if(instance){
                const A vt=r.get<A>(instance);need(image(vt),Code::Context,"InstanceData keyword vtable unavailable");
                need(r.get<A>(vt+8)==base+Rva::recdb46195687,Code::Context,"InstanceData keyword getter identity mismatch");
                const A selected=r.get<A>(instance+0xA0);component=selected?selected:component;
            }
            const auto found=keywordForm(component,keyword);
            if(found==Truth::Unknown)code=Code::Context;
            return found;
        }catch(const Failure& f){
            if(fatal(f))throw;code=f.code==Code::Read?Code::Read:Code::Context;return Truth::Unknown;
        }
    }
    BaseDamageInputs damageInputs(const DamageRetention::Equipped& equipped){
        BaseDamageInputs out{};
        out.weapon=equipped.weapon;out.instance=equipped.instance;out.weaponId=equipped.id;
        out.currentEquippedEstimate=true;out.actualHit=false;
        if(!ptr(instance)){out.defaultBase.code=out.defaultQ.code=out.gateCode=Code::Weapon;return out;}
        struct Row {A type=0,curve=0;unsigned id=0;std::uint32_t raw=0;};
        std::array<Row,64> inputRows{};unsigned rowCount=0;
        try{out.defaultRaw=r.get<std::uint16_t>(instance+0x17C);out.defaultBase={static_cast<float>(out.defaultRaw),DamageInputState::Ready,Code::Ready,ActorValueInputState::NotRead,false};}
        catch(const Failure& f){if(fatal(f))throw;out.defaultBase.code=f.code==Code::Read?Code::Read:Code::BaseDamage;}
        try{out.weaponCurve=r.get<A>(weapon+0x428);out.weaponLevelFloor=r.get<std::uint16_t>(weapon+0x418);}
        catch(const Failure& f){if(fatal(f))throw;out.weaponCurve=0;out.defaultBase.state=DamageInputState::Unknown;out.defaultBase.code=f.code==Code::Read?Code::Read:Code::BaseDamage;}
        try{out.defaultType=r.get<A>(base+Rva::rbcad49291fce);if(out.defaultType){const auto h=r.block<0x28>(out.defaultType);need(at<A>(h.data(),0)==base+Rva::r7c515fc76ff7&&(out.defaultTypeId=at<unsigned>(h.data(),0x20))!=0,Code::DamageType);}}
        catch(const Failure& f){if(fatal(f))throw;out.defaultType=0;out.defaultTypeId=0;}
        bool tableFailed=false;Code tableError=Code::DamageType;
        try{
            const A table=r.get<A>(instance+0xE8);
            if(table){
                need(ptr(table),Code::DamageType);const auto h=r.block<20>(table);
                const A rows=at<A>(h.data(),0);const unsigned count=at<unsigned>(h.data(),16);
                need(count<=inputRows.size()&&(!count||ptr(rows)),Code::DamageType);
                r.rows<24>(rows,count,[&](const unsigned char* row,A){
                    const A type=at<A>(row,0);need(ptr(type),Code::DamageType);
                    const auto th=r.block<0x28>(type);const unsigned id=at<unsigned>(th.data(),0x20);
                    need(at<A>(th.data(),0)==base+Rva::r7c515fc76ff7&&id!=0,Code::DamageType);
                    inputRows[rowCount++]={type,at<A>(row,16),id,at<unsigned>(row,8)};
                });
            }
            out.rows=rowCount;
        }catch(const Failure& f){if(fatal(f))throw;rowCount=0;tableFailed=true;tableError=f.code==Code::Read?Code::Read:Code::DamageType;}
        bool curvesNeeded=out.weaponCurve!=0;
        for(unsigned i=0;i<rowCount;++i)curvesNeeded=curvesNeeded||inputRows[i].curve!=0;
        const auto level=levels(curvesNeeded);
        out.instanceLevel=level.instanceLevel;out.defaultLevel=level.defaultLevel;out.typeLevel=level.typeLevel;
        out.instanceLevelReady=level.instanceReady;out.defaultLevelReady=level.defaultReady;out.typeLevelReady=level.typeReady;
        if(out.weaponCurve){
            if(!level.defaultReady){out.defaultBase={missing,DamageInputState::Unknown,level.code,ActorValueInputState::NotRead,false};}
            else if(out.defaultLevel!=0){
                const auto curve=curveInput(out.weaponCurve,std::max<unsigned>(out.defaultLevel,out.weaponLevelFloor));
                if(curve.state==DamageInputState::Ready){
                    if(curve.curveFallback)out.defaultBase.curveFallback=true;
                    else out.defaultBase=curve;
                }else out.defaultBase=curve;
            }
        }
        out.defaultQ=qInput(out.defaultType);

        auto bucket=[&](A type,unsigned id)->DamageTypeInput&{
            for(unsigned i=0;i<out.count;++i)if(out.types[i].type==type)return out.types[i];
            need(out.count<out.types.size(),Code::DamageType,"damage-type bucket capacity exceeded");
            auto& value=out.types[out.count++];value.type=type;value.id=id;return value;
        };
        try{
            for(unsigned i=0;i<rowCount;++i){
                const auto& row=inputRows[i];auto& typed=bucket(row.type,row.id);++typed.rowCount;
                if(!typed.rowReady&&typed.rowCount==1){typed.rowBase=0;typed.rowReady=true;}
                typed.rawAmount+=row.raw;if(row.curve&&!typed.curve)typed.curve=row.curve;
                float amount=static_cast<float>(row.raw);
                if(row.curve){
                    if(!level.typeReady){amount=missing;typed.rowReady=false;typed.baseCode=level.code;}
                    else{
                        const auto evaluated=curveInput(row.curve,level.typeLevel);
                        if(evaluated.state!=DamageInputState::Ready){amount=missing;typed.rowReady=false;typed.baseCode=evaluated.code;}
                        else if(evaluated.curveFallback){amount=static_cast<float>(row.raw);}
                        else{amount=nativeTruncateInteger(evaluated.value);if(!std::isfinite(amount)){typed.rowReady=false;typed.baseCode=Code::BaseDamage;}}
                    }
                }
                if(typed.rowReady){
                    typed.rowBase+=amount;
                    if(!std::isfinite(typed.rowBase)){typed.rowReady=false;typed.baseCode=Code::BaseDamage;}
                }
            }
        }catch(const Failure& f){if(fatal(f))throw;tableFailed=true;tableError=f.code==Code::Read?Code::Read:Code::DamageType;}
        if(rowCount==0)out.rows=0;

        Code gateCode=Code::Ready;const auto gate=unarmedInjectionGate(gateCode);
        out.unarmedGate=gate;out.gateCode=gateCode;
        if(tableFailed&&out.gateCode==Code::Ready)out.gateCode=tableError;
        bool injectionComplete=gate==Truth::Rejected;
        if(gate==Truth::Accepted){
            injectionComplete=true;
            constexpr std::array<A,4> avSlots{Rva::r52169ab74df5,Rva::r26bbfcec0f00,Rva::r6633e509fa45,Rva::r5ce0fc9e091a};
            constexpr std::array<A,4> typeSlots{Rva::r877929c03d91,Rva::rd7507fe32508,Rva::rd6ea520c6c1f,Rva::r2d490f48fd15};
            for(unsigned i=0;i<avSlots.size();++i){
                auto& channel=out.injection[i];
                try{
                    channel.avif=r.get<A>(base+avSlots[i]);
                    if(!channel.avif){channel.amount=0;channel.observation=ActorValueInputState::NoAvif;channel.code=Code::Ready;continue;}
                    const float value=av(source,channel.avif);
                    if(value<=0){channel.amount=0;channel.observation=ActorValueInputState::ReadZero;channel.code=Code::Ready;continue;}
                    channel.type=r.get<A>(base+typeSlots[i]);need(ptr(channel.type),Code::DamageType,"unarmed injection type unavailable");
                    const auto h=r.block<0x28>(channel.type);channel.typeId=at<unsigned>(h.data(),0x20);
                    need(at<A>(h.data(),0)==base+Rva::r7c515fc76ff7&&channel.typeId!=0,Code::DamageType,"unarmed injection type identity mismatch");
                    channel.amount=nativeTruncateInteger(value);need(std::isfinite(channel.amount),Code::BaseDamage,"unarmed injection integer conversion failed");
                    channel.observation=ActorValueInputState::ReadNonzero;channel.code=Code::Ready;
                    auto& typed=bucket(channel.type,channel.typeId);typed.injectedBase+=channel.amount;
                    need(std::isfinite(typed.injectedBase),Code::BaseDamage,"unarmed injection aggregate nonfinite");
                    ++out.injectedChannels;
                }catch(const Failure& f){
                    if(fatal(f))throw;channel.code=f.code==Code::Read?Code::Read:Code::Av;channel.observation=ActorValueInputState::Unavailable;injectionComplete=false;
                }
            }
        }
        for(unsigned i=0;i<out.count;++i){
            auto& type=out.types[i];
            type.defaultSharesType=type.type==out.defaultType;
            if(type.rowCount==0){type.rowBase=0;type.rowReady=true;}
            type.injectionReady=injectionComplete;
            type.q=qInput(type.type);
            if(type.rowReady&&type.injectionReady){
                type.base=type.rowBase+type.injectedBase;
                type.state=type.q.state==DamageInputState::Ready?DamageInputState::Ready:DamageInputState::Unknown;
                type.baseCode=tableFailed?Code::DamageType:(type.rowReady&&type.injectionReady?Code::Ready:Code::BaseDamage);
            }else{
                type.base=missing;type.state=DamageInputState::Unknown;
                if(type.baseCode==Code::Starting)type.baseCode=tableFailed?Code::DamageType:Code::BaseDamage;
            }
        }
        bool ready=!tableFailed&&out.defaultBase.state==DamageInputState::Ready&&out.defaultQ.state==DamageInputState::Ready&&gate!=Truth::Unknown;
        for(unsigned i=0;i<out.count;++i)ready=ready&&out.types[i].state==DamageInputState::Ready;
        out.state=ready?DamageInputState::Estimate:DamageInputState::Unknown;
        return out;
    }
    SourceScaleProbe sourceScale(){
        Section scope(r.out.diagnostics,"source scale");
        SourceScaleProbe out{};
        auto one=[&](A offset){
            const unsigned char value=r.get<unsigned char>(base+offset+0x10);
            return value?Truth::Accepted:Truth::Rejected;
        };
        auto rejected=[&](Truth condition){
            out.condition=condition;
            const auto factor=CombatMath::nativeSourceScale({condition,Truth::Unknown,missing});
            out.value=factor.value;return out;
        };

        const auto enabled=one(Rva::r9e83f41f5513);
        if(enabled==Truth::Rejected)return rejected(enabled);
        if(r.get<unsigned char>(source+0x26)==0xB9)return rejected(Truth::Rejected);
        if(!target)return rejected(Truth::Rejected);

        const unsigned char targetType=r.get<unsigned char>(target+0x26);
        const bool targetPlayer=targetType==0xB9;
        const bool targetLookupBypass=r.get<unsigned char>(base+Rva::r6bb3ba42e245)!=0;
        Truth targetEligibility=Truth::Accepted;
        if(!targetLookupBypass&&!targetPlayer){
            if(targetType!=0x55)targetEligibility=Truth::Rejected;
            else{
                const A npc=r.get<A>(target+0xC0);
                if(!npc)targetEligibility=Truth::Rejected;
                else{
                    const A manager=r.get<A>(base+Rva::r4debfc0a855e);
                    if(!manager)targetEligibility=Truth::Rejected;
                    else throw Failure{Code::SourceScale,"target eligibility requires an unmodeled native lookup/virtual"};
                }
            }
        }
        if(targetEligibility==Truth::Rejected)return rejected(Truth::Rejected);

        const auto levelRuleEnabled=one(Rva::r6c402f90fc98);
        bool ownerPresent=false;
        bool boundsPresent=false;
        if(levelRuleEnabled!=Truth::Accepted){
            ownerPresent=r.get<A>(source+0xC0)!=0;
            if(ownerPresent){
                const auto bounds=r.block<4>(source+0x8C8);
                boundsPresent=at<unsigned short>(bounds.data(),0)!=0&&at<unsigned short>(bounds.data(),2)!=0;
            }
        }
        CombatMath::SourceScaleGate gate{};
        gate.enabled=enabled;
        gate.sourceIsPlayer=false;
        gate.targetPresent=true;
        gate.targetIsPlayer=targetPlayer;
        gate.targetLookupBypass=targetLookupBypass;
        gate.targetEligibility=targetEligibility;
        gate.levelRuleEnabled=levelRuleEnabled;
        gate.sourceOwnerPresent=ownerPresent;
        gate.sourceLevelBoundsPresent=boundsPresent;
        out.condition=CombatMath::nativeSourceScaleCondition(gate);
        if(out.condition==Truth::Rejected)return rejected(out.condition);
        if(out.condition==Truth::Unknown)throw Failure{Code::SourceScale,"native source-scale condition unresolved"};
        out.value=selectedScale(&out.selector);
        return out;
    }
    float baseMap(A wrapper,A av){
        const A table=r.get<A>(wrapper+8);if(!table)return 0;need(ptr(table),Code::Av);
        const auto h=r.block<20>(table);const A rows=at<A>(h.data(),0);const auto count=at<unsigned>(h.data(),16);need(count<=128&&(!count||ptr(rows)),Code::Av);
        float value=0;bool found=false;
        r.rows<24>(rows,count,[&](const unsigned char* row,A){if(at<A>(row,0)!=av)return;need(!found,Code::Av,"duplicate template AV");need(at<A>(row,16)==0,Code::Av,"template requires level CURV");value=at<float>(row,8);need(std::isfinite(value),Code::Av);found=true;});
        return value;
    }
    enum class AvValue { Total, CurrentHealth, MaximumHealth };

    float avModifier(const unsigned char* row,A address,unsigned index){
        auto bits=at<unsigned>(row,index*4);

        if(row[12]){
            const auto key=static_cast<unsigned char>((address+index*4)|0x20);
            bits^=0x01010101u*key;
        }
        float value{};
        std::memcpy(&value,&bits,sizeof(value));
        need(std::isfinite(value),Code::Av,"nonfinite decoded AV modifier");
        return value;
    }

    float av(A actor,A avif,unsigned depth=0,AvValue kind=AvValue::Total){
        AvScope trace(r,actor,avif,depth);
        const bool health=kind!=AvValue::Total,maximum=kind==AvValue::MaximumHealth;
        if(!health)for(const auto& v:memo)if(v.actor==actor&&v.av==avif){trace.memo(v.id);r.epAv(actor,avif,v.id,depth,v.value);return v.value;}
        Section scope(r.out.diagnostics,maximum?"AV maximum":"AV total");unsigned id=0;const char* stage="AVIF/owner identity";
        try {
        need(depth<6&&memo.size()<128,Code::Av);form(avif,Rva::r7c537a9648c5,0x78);
        id=r.get<unsigned>(avif+0x20);trace.identify(id);
        if(health)need(id==0x000002D4u,Code::Av,"Health AVIF identity mismatch");
        const auto header=r.block<0x28>(actor);need(header[0x26]==0x55||header[0x26]==0xB9,Code::Av);
        const A vt=r.get<A>(actor+0x50);need(image(vt)&&r.get<A>(vt+8)==base+Rva::ra459d8afa178,Code::Av);
        const auto h=r.block<0x28>(avif+0x1DC);const auto flags=at<unsigned>(h.data(),0),extra=at<unsigned>(h.data(),4);
        const auto index=at<int>(h.data(),maximum?0x18:0x14);const float lo=at<float>(h.data(),0x20),hi=at<float>(h.data(),0x24);
        need(std::isfinite(lo)&&std::isfinite(hi)&&lo<=hi,Code::Av);
        auto save=[&](float v){need(std::isfinite(v),Code::Av);v=std::clamp(v,lo,hi);if(!health)memo.push_back({actor,avif,v,id});r.epAv(actor,avif,id,depth,v);return v;};

        if((flags&(maximum?0x20:0x10))&&index>=0&&index<4096){
            trace.stage(maximum?"AV maximum cache":"AV total cache");
            bool clean=false;float total=missing;
            try {
                const A holder=r.get<A>(actor+0x748);need(ptr(holder),Code::Av);const A cache=r.get<A>(holder+0xC8);need(ptr(cache),Code::Av);
                const auto ch=r.block<20>(cache+(maximum?0x50:0x38));const A rows=at<A>(ch.data(),0);const auto count=at<unsigned>(ch.data(),16);
                need(count<=4096&&static_cast<unsigned>(index)<count&&ptr(rows),Code::Av);
                const auto row=r.block<8>(rows+index*8ULL);clean=!row[4];total=at<float>(row.data(),0);
            }catch(const Failure& f){if(fatal(f))throw;}
            if(clean){++r.out.diagnostics.cacheHits;return save(total);}
        }
        stage="special native AV provider";trace.stage(stage);
        for(A off:{0x10ULL,0x40ULL,0x90ULL,0x2F8ULL,0x150ULL,0xD8ULL,8ULL,0x230ULL,0x1C8ULL}){
            if(health&&off==0xD8)continue;
            need(r.provider(base+Rva::r5982057c43f6+off)!=avif,Code::Av);
        }
        stage="AV base override/template";trace.stage(stage);
        const auto store=r.block<0x68>(actor+0x558);const bool alternate=store[0]&&(extra&0x20);const unsigned bo=alternate?0x38:8,mo=alternate?0x50:0x20;
        float value=0;bool found=false;
        auto bounds=[](A begin,A end,unsigned stride){need(end>=begin&&(end-begin)%stride==0&&(end-begin)/stride<=1024&&(! (end-begin)||ptr(begin)),Code::Av);};
        A begin=at<A>(store.data(),bo),end=at<A>(store.data(),bo+8);bounds(begin,end,8);
        r.rows<8>(begin,static_cast<std::size_t>((end-begin)/8),[&](const unsigned char* row,A){if(at<unsigned>(row,4)==id){need(!found,Code::Av);found=true;value=at<float>(row,0);}});
        if(!found){
            const A npc=r.get<A>(actor+0xC0),owner=npc+0x170;need(ptr(npc)&&r.get<A>(owner)==base+Rva::r1b0b72513945&&r.get<A>(base+Rva::rf5abd933549c)==base+Rva::r53732b2a27fe,Code::Av);
            value=baseMap(owner+0xA0,avif);
            if(r.get<unsigned>(npc+0x18)&8){const A x=r.get<A>(owner+0xB8),y=r.get<A>(owner+0x170);if(x)value+=baseMap(x+0xD0,avif);if(y)value+=baseMap(y+0x60,avif);}
            float def=0;
            if(flags&0x400){}else if(flags&0x800)def=1;else if(flags&0x1000)def=100;else if(flags&0x2000)def=at<float>(h.data(),0x1C);
            else {
                const A callback=r.get<A>(avif+0x148);
                if(callback){
                    need(ptr(callback),Code::Av);const A cv=r.get<A>(callback);need(image(cv),Code::Av);const A method=r.get<A>(cv+0x10);need(image(method),Code::Av);
                    if(method==base+Rva::r1019113917c9){
                        const A list=r.get<A>(avif+0x208);need(ptr(list),Code::Av);const auto lh=r.block<20>(list+0x88);const A rows=at<A>(lh.data(),0);const unsigned count=at<unsigned>(lh.data(),16);need(count<=64&&(!count||ptr(rows)),Code::Av);
                        for(unsigned i=0;i<count;++i){const A child=r.get<A>(rows+i*8ULL);if(child&&r.get<unsigned char>(child+0x26)==0x78){need(child!=avif,Code::Av);def+=av(actor,child,depth+1);}}
                    }else if(method==base+Rva::r95e600acd136&&r.get<A>(callback+8)==base+Rva::r9d3788d392c7){const A child=r.get<A>(base+Rva::r65c688e47c37);need(child!=avif,Code::Av);def=av(actor,child,depth+1)*setting(Rva::r284108d59438,"fAVDMeleeDamageMult");}
                    else if(method==base+Rva::r95e600acd136&&r.get<A>(callback+8)==base+Rva::r0a54a8676cfb){

                        need(r.get<unsigned char>(actor+0x26)==0xB9,Code::Av,"ConsecutiveHitCount provider is player-only");
                        def=static_cast<float>(r.get<unsigned char>(actor+0xAAC));
                    }else throw Failure{Code::Av,"unsupported derived AV callback"};
                }
            }
            value+=def;
        }
        need(std::isfinite(value),Code::Av);value=std::clamp(value,lo,hi);
        if(health){

            trace.stage("Health AV modifiers");
            const A address=actor+0x6F0;
            const auto row=r.block<0x10>(address);
            const float permanent=avModifier(row.data(),address,0);
            const float modifiers=maximum?permanent:
                (permanent+avModifier(row.data(),address,1))+avModifier(row.data(),address,2);
            if(row[12])++r.out.diagnostics.encodedModifiers;
            if(!maximum)++r.out.diagnostics.plainTotals;
            return save(value+modifiers);
        }
        stage="AV modifier vector";trace.stage(stage);
        begin=at<A>(store.data(),mo);end=at<A>(store.data(),mo+8);bounds(begin,end,20);found=false;
        r.rows<20>(begin,static_cast<std::size_t>((end-begin)/20),[&](const unsigned char* row,A a){if(at<unsigned>(row,16)!=id)return;need(!found,Code::Av,"duplicate modifier AV");found=true;
            const float first=avModifier(row,a,0),second=avModifier(row,a,1),third=avModifier(row,a,2);
            if(row[12])++r.out.diagnostics.encodedModifiers;
            value+=(first+second)+third;
        });
        ++r.out.diagnostics.plainTotals;return save(value);
        }catch(const Failure& f){r.epAv(actor,avif,id,depth,missing,f.code,f.detail?f.detail:stage);auto& d=r.out.diagnostics;if(!d.avFailure&&!fatal(f)){d.avFailureId=id;d.avFailure=f.detail?f.detail:stage;}throw;}
    }
    float slot(A actor,A offset){return av(actor,r.get<A>(base+offset));}
    float apBonus(){
        Section scope(r.out.diagnostics,"AP");auto& d=r.out.diagnostics;
        const unsigned kind=r.get<unsigned char>(weapon+0x3C3);if(kind==10||kind==11)return d.apBonus=0;
        const A definition=r.get<A>(base+Rva::r32c3f002fcd3);if(!definition)return d.apBonus=0;
        d.apAv=av(source,definition);if(d.apAv<=0)return d.apBonus=0;
        try{d.apCoefficient=r.get<float>(instance+0x134);}catch(const Failure& f){if(fatal(f))throw;throw Failure{Code::Ap,"InstanceData+134 unavailable"};}
        need(std::isfinite(d.apCoefficient),Code::Ap,"InstanceData+134 nonfinite");return d.apBonus=(d.apAv*d.apCoefficient)*0.01f;
    }
    unsigned weaponFlags(){
        const auto h=r.block<20>(instance+0x148);auto& d=r.out.diagnostics;
        d.criticalBase=at<float>(h.data(),0);d.sneakBase=at<float>(h.data(),4);return at<unsigned>(h.data(),16);
    }
    unsigned formType(A p){need(ptr(p),Code::Context);const auto h=r.block<0x28>(p);need(image(at<A>(h.data(),0)),Code::Context);return h[0x26];}
    A extra(A actor,unsigned kind){
        const A root=r.get<A>(actor+0xA0);if(!root)return 0;need(ptr(root),Code::Context);const auto h=r.block<24>(root+0x10);
        const A begin=at<A>(h.data(),0),end=at<A>(h.data(),8),cap=at<A>(h.data(),16);
        need(end>=begin&&cap>=end&&(end-begin)%16==0&&(end-begin)/16<=512&&(!(end-begin)||ptr(begin)),Code::Context);
        A result=0;unsigned previous=0;bool first=true;
        for(A atRow=begin;atRow<end;atRow+=16){const auto row=r.block<16>(atRow);const auto type=at<unsigned short>(row.data(),0);need(first||type>previous,Code::Context);first=false;previous=type;if(type==kind)result=at<A>(row.data(),8);}
        return result;
    }

    Truth keywordArrays(A form,A keyword,std::vector<A> ancestors={},const std::array<unsigned char,0x40>* first=nullptr){
        need(ptr(form)&&ancestors.size()<8&&std::find(ancestors.begin(),ancestors.end(),form)==ancestors.end(),Code::Context,"keyword parent pointer/cycle/depth invalid");ancestors.push_back(form);
        const auto h=first?*first:r.block<0x40>(form);
        if((at<A>(h.data(),0x38)>>( (keyword>>8)&63 ))&1){
            const A begin=at<A>(h.data(),0x10),end=at<A>(h.data(),0x18);need(end>=begin&&(end-begin)%8==0&&(end-begin)/8<=512&&(!(end-begin)||ptr(begin)),Code::Context,"keyword array bounds/count invalid");
            std::vector<A> keys(static_cast<std::size_t>((end-begin)/8));if(!keys.empty())r.bytes(begin,keys.data(),keys.size()*8);

            if(std::find(keys.begin(),keys.end(),keyword)!=keys.end())return Truth::Accepted;
        }
        const A parent=at<A>(h.data(),0x30);return parent?keywordArrays(parent,keyword,ancestors):Truth::Rejected;
    }
    Truth keywordForm(A form,A keyword){
        need(ptr(form),Code::Context,"keyword component address invalid");
        const auto h=r.block<0x40>(form);const A vt=at<A>(h.data(),0);need(image(vt),Code::Context,"keyword component vtable invalid");
        const A intrinsic=r.get<A>(vt+0x50);const auto arrays=keywordArrays(form,keyword,{},&h);
        if(arrays==Truth::Accepted)return arrays;
        if(intrinsic==base+Rva::rdc9a770db9f2)return Truth::Rejected;
        keywordUnknown("HasKeyword root intrinsic getter unresolved",form,intrinsic);return Truth::Unknown;
    }
    void resolveKeywordReplacement(A actor){
        auto& b=keywordReplacement;
        b.state="B6 lookup";b.extra=extra(actor,0xB6);
        if(!b.extra){b.state="no B6";b.resolved=true;return;}

        b.state="B6 header unverified";need(ptr(b.extra),Code::Context,"B6 keyword source pointer invalid");
        const auto h=r.block<24>(b.extra);need(at<A>(h.data(),0)==base+Rva::rc57ffa7272bf,Code::Context,"B6 keyword source is not ExtraInstanceData");b.instance=at<A>(h.data(),0x10);
        if(!b.instance){b.state="B6 instance null; ordinary component";b.resolved=true;return;}
        b.state="B6 instance/getter unreadable";need(ptr(b.instance),Code::Context,"B6 keyword instance pointer invalid");
        const A vt=r.get<A>(b.instance);need(image(vt),Code::Context,"B6 keyword instance vtable unavailable");b.method=r.get<A>(vt+8);

        if(b.method==base+Rva::rdc9a770db9f2){b.state="getter returns null; ordinary component";b.resolved=true;return;}

        const A offset=b.method==base+Rva::recdb46195687?0xA0:(b.method==base+Rva::rfce38180fe12?0x28:0);
        if(!offset){b.state="keyword getter unresolved";keywordUnknown("HasKeyword B6 keyword getter unresolved",b.instance,b.method);return;}
        b.state="replacement component unreadable";b.component=r.get<A>(b.instance+offset);
        need(!b.component||ptr(b.component),Code::Context,"B6 replacement keyword component pointer invalid");
        b.state=b.component?"replacement component present":"component null; ordinary component";b.resolved=true;
    }
    Truth npcKeywords(A npc,A keyword,A replacement=0,bool contextResolved=true){

        const A component=npc+0x1B0,vt=r.get<A>(component+8);need(image(vt),Code::Context,"NPC keyword interface vtable unavailable");
        const A method=r.get<A>(vt+0x10);
        if(method!=base+Rva::rb198de319fd9&&method!=base+Rva::r2208221b813b){keywordUnknown("HasKeyword NPC interface override unresolved",component,method);return Truth::Unknown;}
        const auto result=contextResolved?keywordForm(replacement?replacement:component,keyword):Truth::Unknown;if(result==Truth::Accepted||method==base+Rva::rb198de319fd9)return result;

        const A implicit=r.get<A>(base+Rva::raccf4deb1f91);if(implicit!=keyword)return result;
        if(r.get<unsigned>(npc+0x18)&8){const A race=r.get<A>(npc+0x228);if(race){need(formType(race)==0x1B,Code::Context,"NPC keyword Race identity unavailable");if(r.get<unsigned>(race+0x27C)&0x200)return result;}}

        const unsigned flags=r.get<unsigned>(npc+0x98);
        return CombatMath::disjunction(result,((flags&1)!=0)==((flags&0x80000)==0)?Truth::Accepted:Truth::Rejected);
    }
    template<class F> Truth keywordBranch(const F& fn){
        try{return fn();}catch(const Failure& f){if(fatal(f))throw;if(keywordError==Code::Ready){keywordError=f.code;keywordFailure=f.detail?f.detail:reason(f.code);}
            keywordUnknown(f.detail?f.detail:reason(f.code));return Truth::Unknown;}
    }
    Truth genericKeywords(A component,A keyword,bool contextResolved,A replacement){
        if(!contextResolved)return Truth::Unknown;
        const A vt=r.get<A>(component+8);need(image(vt),Code::Context,"keyword interface vtable unavailable");const A method=r.get<A>(vt+0x10);
        if(method!=base+Rva::rb198de319fd9){keywordUnknown("HasKeyword component override unresolved",component,method);return Truth::Unknown;}
        return keywordForm(replacement?replacement:component,keyword);
    }
    A keywordReference(unsigned handle){
        if(!handle)return 0;
        const A table=r.get<A>(base+Rva::rb9dd4769a59d);need(ptr(table),Code::Context,"keyword reference handle table unavailable");
        const auto row=r.block<16>(table+(handle&0x7FFFF)*16ULL);
        if((at<unsigned>(row.data(),0)&0xFFF80000)!=((handle&0x7FF80000)|0x80000000))return 0;
        const A value=at<A>(row.data(),8);if(!value)return 0;need(value>=0x10028&&ptr(value-0x28),Code::Context,"keyword reference handle pointer invalid");return value-0x28;
    }
    Truth extraKeywords(A actor,A keyword){

        const A link=extra(actor,0x1B);const unsigned handle=link?r.get<unsigned>(link+8):r.get<unsigned>(base+Rva::r1dcded409d09);
        const A reference=keywordReference(handle);A owner=actor;
        if(reference){const auto h=r.block<0x28>(reference);need(image(at<A>(h.data(),0)),Code::Context,"keyword linked reference identity unavailable");if(at<unsigned>(h.data(),0x18)&0x20)owner=reference;}
        const A data=extra(owner,0x85);if(!data)return Truth::Rejected;

        const auto h=r.block<20>(data+8);const A rows=at<A>(h.data(),0);const unsigned count=at<unsigned>(h.data(),16);
        need(count<=256&&(!count||ptr(rows)),Code::Context,"Extra85 keyword vector invalid");Truth result=Truth::Rejected;
        for(unsigned i=0;i<count&&result!=Truth::Accepted;++i){const A key=r.get<A>(rows+i*24ULL+8);if(!key)continue;
            const A capacity=r.get<A>(base+Rva::rf295e28d301f);if(!capacity)continue;
            need(capacity<=65536&&!(capacity&(capacity-1)),Code::Context,"Extra85 keyword map capacity unsupported");const A slots=r.get<A>(base+Rva::rc888fcbfafb5);need(ptr(slots),Code::Context,"Extra85 keyword map unavailable");
            A index=(key>>3)&(capacity-1),component=0;std::array<A,64> seen{};unsigned used=0;
            while(index!=capacity){need(index<capacity&&used<seen.size()&&std::find(seen.begin(),seen.begin()+used,index)==seen.begin()+used,Code::Context,"Extra85 keyword map chain invalid");seen[used++]=index;
                const auto row=r.block<24>(slots+index*24);const auto next=at<unsigned>(row.data(),16);if(next==0xFFFFFFFF){need(used==1,Code::Context,"Extra85 keyword map chain reaches an empty slot");break;}
                if(at<A>(row.data(),0)==key){component=at<A>(row.data(),8);break;}index=next;
            }
            if(!component)continue;need(ptr(component),Code::Context,"Extra85 keyword component invalid");
            result=CombatMath::disjunction(result,keywordBranch([&]{
                const A vt=r.get<A>(component+8);need(image(vt),Code::Context,"Extra85 keyword interface invalid");
                const A wrapper=r.get<A>(vt+8),method=r.get<A>(vt+0x10);
                if(wrapper!=base+Rva::rc1aea83ca0ea){keywordUnknown("Extra85 keyword wrapper unresolved",component,wrapper);return Truth::Unknown;}

                if(method==base+Rva::rb198de319fd9)return keywordForm(component,keyword);
                if(method==base+Rva::r2208221b813b){need(component>=0x101B0&&formType(component-0x1B0)==0x3D,Code::Context,"Extra85 NPC component identity unavailable");return npcKeywords(component-0x1B0,keyword);}
                keywordUnknown("Extra85 keyword override unresolved",component,method);return Truth::Unknown;
            }));
        }
        return result;
    }
    Truth keyword(unsigned page,A keyword){
        keywordReason="";keywordUnknownSource=keywordUnknownMethod=0;keywordReplacement={};keywordError=Code::Ready;keywordFailure="";
        if(!keyword)return Truth::Rejected;need(formType(keyword)==4,Code::Context);
        if(kinds[page]==1){const A selected=r.get<A>(instance+0xA0);return keywordForm(selected?selected:weapon+0x1A8,keyword);}
        if(kinds[page]!=0){keywordUnknown("HasKeyword plain-Form context unsupported");return Truth::Unknown;}
        const A actor=objects[page],vt=r.get<A>(actor);need(image(vt)&&r.get<A>(vt+0x7B8)==base+Rva::re5cc959f54c3,Code::Context);
        if(hasStateKeyword(*this,keyword)){
            if(const auto state=readStateOverride(*this,actor))return *state;
        }
        keywordBranch([&]{resolveKeywordReplacement(actor);return keywordReplacement.resolved?Truth::Rejected:Truth::Unknown;});const auto& replacement=keywordReplacement;
        Truth result=keywordBranch([&]{const A npc=r.get<A>(actor+0xC0);need(formType(npc)==0x3D,Code::Context,"Actor keyword base is not a supported NPC");return npcKeywords(npc,keyword,replacement.component,replacement.resolved);});
        if(result==Truth::Accepted)return result;
        result=CombatMath::disjunction(result,keywordBranch([&]{return extraKeywords(actor,keyword);}));if(result==Truth::Accepted)return result;
        result=CombatMath::disjunction(result,keywordBranch([&]{
            const A db=extra(actor,0xDB);if(!db||!r.get<unsigned char>(db+0x18))return Truth::Rejected;

            const A data=r.get<A>(db+8);if(!data)return Truth::Rejected;need(ptr(data),Code::Context,"ExtraDB keyword provider invalid");
            return genericKeywords(data+0x28,keyword,replacement.resolved,replacement.component);
        }));if(result==Truth::Accepted)return result;
        result=CombatMath::disjunction(result,keywordBranch([&]{const A provider=r.get<A>(actor+0x7A8);return provider?genericKeywords(provider+0x80,keyword,replacement.resolved,replacement.component):Truth::Rejected;}));
        return result;
    }
    bool hasPerk(A actor,A perk){
        form(perk,Rva::r8ad3720f8dff,0x73);const A npc=r.get<A>(actor+0xC0);need(formType(npc)==0x3D,Code::Context);
        const A table=r.get<A>(npc+0x208);
        if(table){const auto h=r.block<16>(table);const A begin=at<A>(h.data(),0),end=at<A>(h.data(),8);need(end>=begin&&(end-begin)%8==0&&(end-begin)/8<=4096,Code::Context);
            A previous=0;bool found=false;for(A pos=begin;pos<end;){const auto bytes=static_cast<std::size_t>(std::min<A>(4096,end-pos));std::vector<A> rows(bytes/8);r.bytes(pos,rows.data(),bytes);
                for(A key:rows){need(key>=previous,Code::Context);previous=key;found=found||key==perk;}pos+=bytes;}if(found)return true;
        }
        const A wrapper=r.get<A>(actor+0x7B0);if(!wrapper)return false;const A dynamic=r.get<A>(wrapper);if(!dynamic)return false;
        const auto h=r.block<24>(dynamic);const A slots=at<A>(h.data(),8),count=at<A>(h.data(),16);if(!count)return false;need(count<=65536&&!(count&(count-1))&&ptr(slots),Code::Context);
        A hash=0xCBF29CE484222325ULL;for(unsigned i=0;i<8;++i){hash^=static_cast<unsigned char>(perk>>(8*i));hash*=0x100000001B3ULL;}
        A index=hash&(count-1);std::array<A,64> seen{};unsigned used=0;
        while(index!=count){need(index<count&&used<seen.size()&&std::find(seen.begin(),seen.begin()+used,index)==seen.begin()+used,Code::Context);seen[used++]=index;
            const auto row=r.block<16>(slots+index*16);const unsigned next=at<unsigned>(row.data(),8);if(next==0xFFFFFFFF){need(used==1,Code::Context);return false;}if(at<A>(row.data(),0)==perk)return true;index=next;}
        return false;
    }
    float predictedMelee(A actor){
        if(actor!=source)return missing;

        switch(r.get<unsigned char>(weapon+0x3C3)){
        case 0:
        case 1:
        case 5:
        case 6:
            return 1.0f;
        case 9:
            return 0.0f;
        default:
            return missing;
        }
    }
    float healthPercentage(A actor){
        const A health=r.get<A>(base+Rva::r5982057c43f6+0xD8);
        const float current=av(actor,health,0,AvValue::CurrentHealth);
        const float maximum=av(actor,health,0,AvValue::MaximumHealth);
        need(maximum>0&&current>=0&&current<=maximum,Code::Av,"invalid current or maximum Health");
        return current/maximum;
    }
    float isBleedingOut(A actor){
        const auto type=formType(actor);
        need(type==0x55||type==0xB9,Code::Context,"IsBleedingOut requires an Actor");

        const auto state=(r.get<unsigned>(actor+0x1B0)>>17)&0xF;
        if(state==8||state==9)return 1.0f;

        const A process=r.get<A>(actor+0x748);
        if(!process)return 0.0f;
        need(ptr(process),Code::Context,"IsBleedingOut process unavailable");
        const A stateData=r.get<A>(process+8);
        if(!stateData)return 0.0f;
        need(ptr(stateData),Code::Context,"IsBleedingOut process data unavailable");
        return r.get<unsigned char>(stateData+0x51D)!=0?1.0f:0.0f;
    }
    float movementSpeed(A actor){
        const auto type=formType(actor);
        need(type==0x55||type==0xB9,Code::Context,"GetMovementSpeed actor type unavailable");
        const A movementVtable=r.get<A>(actor+0x148);
        need(image(movementVtable)&&r.get<A>(movementVtable+0x30)==base+HudLayout::h1f799002d45c,
             Code::Context,"GetMovementSpeed getter identity mismatch");
        const A process=r.get<A>(actor+0x748);
        if(!process)return 0;
        need(ptr(process),Code::Context,"GetMovementSpeed actor process unavailable");
        if(!(r.get<unsigned>(actor+0x874)&2)){
            const A extraList=r.get<A>(actor+0xA0);
            need(ptr(extraList),Code::Context,"GetMovementSpeed extra list unavailable");

            if(r.get<std::uint64_t>(extraList+0x38)&(1ull<<37))return 0;
        }
        const A state=r.get<A>(process+8);
        if(!state)return 0;
        need(ptr(state),Code::Context,"GetMovementSpeed process data unavailable");
        const float value=r.get<float>(state+0x470);
        need(std::isfinite(value),Code::Context,"GetMovementSpeed sample unavailable");
        return value;
    }
    float petOwnerInDailyOp(A pet){
        const A keyword=formObject(Ep36Policy::worldPetOwnerLink,"WorldPetOwnerLink lookup failed");
        need(keyword&&formType(keyword)==4&&r.get<unsigned>(keyword+0x20)==Ep36Policy::worldPetOwnerLink,
             Code::Context,"WorldPetOwnerLink keyword unavailable");
        const A owner=actorAlias(pet,keyword);
        need(ptr(owner),Code::Context,"linked world-pet owner unavailable");
        const auto type=formType(owner);
        need(type==0x55||type==0xB9,Code::Context,"linked world-pet owner is not an Actor");
        const A cell=r.get<A>(owner+0xA8);
        if(!cell)return 0.0f;
        need(ptr(cell),Code::Context,"linked world-pet owner cell unavailable");
        return r.get<unsigned char>(cell+0x2D0)==2?1.0f:0.0f;
    }
    Truth conditionList(A node,unsigned page,std::vector<A> forms={},
                        ResistanceEp37CandidateTrace* trace=nullptr,
                        ResistanceEp94CandidateTrace* trace94=nullptr){
        need(page<contextCount&&contextCount<=4&&forms.size()<=4,Code::Context);const A actor=objects[page];const bool isActor=kinds[page]==0,isWeapon=kinds[page]==1;
        A context=0;unsigned contextId=0;unsigned char contextFormType=0,contextKind=0xFF;
        if(trace94){
            context=objects[page];contextKind=static_cast<unsigned char>(kinds[page]);
            if(context){
                try{contextFormType=static_cast<unsigned char>(formType(context));contextId=r.get<unsigned>(context+0x20);}
                catch(const Failure& f){if(fatal(f))throw;}
            }
        }
        std::array<A,16> seen{};std::array<CombatMath::ConditionTerm,16> terms{};unsigned count=0;
        while(node){
            need(ptr(node)&&count<seen.size()&&std::find(seen.begin(),seen.begin()+count,node)==seen.begin()+count,Code::Context);seen[count]=node;
            const auto h=r.block<0x38>(node);const auto fn=at<unsigned short>(h.data(),0x18);const A parameter=at<A>(h.data(),0x20);Truth value=Truth::Unknown;unsigned parameterId=0;unsigned char parameterFormType=0;
            float observed=missing,comparison=at<float>(h.data(),8);Code diagnosticCode=Code::Ready;
            if(fn==560){keywordReason="";keywordUnknownSource=keywordUnknownMethod=0;keywordReplacement={};keywordError=Code::Ready;keywordFailure="";}
            std::array<char,128> functionReason{};
            const bool healthPercent=fn==430;
            const bool bleedingOut=fn==580;
            const bool meleeAttacking=fn==795;
            const bool movement=fn==623;
            const bool petDailyOp=fn==942&&h[0x31]==4&&at<unsigned>(h.data(),0x14)==Ep36Policy::worldPetOwnerLink;
            const bool knownFunction=fn==14||fn==69||fn==72||healthPercent||fn==448||fn==560||bleedingOut||movement||fn==773||meleeAttacking||fn==875||petDailyOp||fn==5001;
            if(!knownFunction){
                std::snprintf(functionReason.data(),functionReason.size(),"unsupported CTDA function %u",fn);
            }
            const char* diagnosticReason=(h[0x30]&2)?"unsupported CTDA flag 0x02":
                (h[0x31]&&!petDailyOp?"unsupported RunOn":(!knownFunction?functionReason.data():"object context or unavailable condition input"));
            auto observeCondition=[&]{r.epObserve([&](EpTrace& t){if(t.active<t.entries.size())t.entries[t.active].conditions.push_back({node,parameter,at<A>(h.data(),0x28),page,static_cast<unsigned>(forms.size()),fn,parameterId,h[0x30],h[0x31],observed,comparison,value,diagnosticCode,value==Truth::Unknown||(fn==560&&diagnosticCode!=Code::Ready)?diagnosticReason:"",fn==560?keywordUnknownSource:0,fn==560?keywordUnknownMethod:0,fn==560?keywordReplacement:KeywordReplacement{}});});};
            try{
                if(parameter&&fn!=773&&!healthPercent&&!bleedingOut&&!movement&&!meleeAttacking&&!petDailyOp){parameterFormType=static_cast<unsigned char>(formType(parameter));parameterId=r.get<unsigned>(parameter+0x20);}
                if(!(h[0x30]&2)&&(h[0x31]==0||petDailyOp)){
                    if(h[0x30]&4){const A global=at<A>(h.data(),8);formType(global);comparison=r.get<float>(global+0x30);}
                    if(fn==14){if(isActor)observed=av(actor,parameter);else if(isWeapon&&parameterId==0x398){const A data=r.get<A>(instance+0xC0);need(ptr(data),Code::Context);observed=static_cast<float>(r.get<unsigned char>(data+0x38));}}
                    else if(fn==773){if(!isActor)observed=0;else{const auto mode=r.get<unsigned>(actor+0x1B8)&0x3C000;observed=(mode==0x18000||mode==0x20000||mode==0x28000)?1.0f:0.0f;}}
                    else if(fn==69&&isActor){const A npc=r.get<A>(actor+0xC0);observed=formType(npc)==0x3D&&parameter&&formType(parameter)==0x1B&&r.get<A>(npc+0x228)==parameter?1.0f:0.0f;}
                    else if(fn==448)observed=!isActor?0.0f:(hasPerk(actor,parameter)?1.0f:0.0f);
                    else if(fn==560){const auto found=keyword(page,parameter);if(found!=Truth::Unknown)observed=found==Truth::Accepted?1.0f:0.0f;else diagnosticReason=keywordReason[0]?keywordReason:"HasKeyword unresolved branch";if(keywordError!=Code::Ready){diagnosticCode=keywordError;diagnosticReason=keywordFailure;}if((found==Truth::Unknown||keywordError!=Code::Ready)&&diagnosticReason&&!r.out.diagnostics.failureReason)r.out.diagnostics.failureReason=diagnosticReason;}
                    else if(healthPercent&&isActor)observed=healthPercentage(actor);
                    else if(bleedingOut&&isActor)observed=isBleedingOut(actor);
                    else if(meleeAttacking&&isActor)observed=predictedMelee(actor);
                    else if(movement&&isActor)observed=movementSpeed(actor);
                    else if(petDailyOp&&isActor){parameterId=Ep36Policy::worldPetOwnerLink;observed=petOwnerInDailyOp(actor);}
                    else if(fn==72&&parameter){const A vt=r.get<A>(parameter);if(r.get<A>(vt+0x190)==base+Rva::r99744a6586e2){A identity=actor;if(isActor){identity=r.get<A>(actor+0xC0);const A changed=extra(actor,0x2B);if(changed){const A p=r.get<A>(changed+8);if(p)identity=p;}}if(isActor||isWeapon)observed=identity==parameter?1.0f:0.0f;}}
                    else if(fn==875){if(!parameter)observed=0;else{need(forms.size()<4&&std::find(forms.begin(),forms.end(),parameter)==forms.end(),Code::Context);auto nested=forms;nested.push_back(parameter);const auto result=conditionList(r.get<A>(parameter+0x28),page,nested);if(result!=Truth::Unknown)observed=result==Truth::Accepted?1.0f:0.0f;}}
                    else if(fn==5001){

                        if(!parameter)observed=0;
                        else{
                            need(kinds[page]==2&&ptr(objects[page]),Code::Context,"GetIsForm requires a base-object context");
                            observed=objects[page]==parameter?1.0f:0.0f;
                        }
                    }
                    value=CombatMath::compareCondition(observed,comparison,h[0x30]>>5);
                }
            }catch(const Failure& f){diagnosticCode=f.code;diagnosticReason=f.detail?f.detail:reason(f.code);if(f.detail&&!r.out.diagnostics.failureReason)r.out.diagnostics.failureReason=f.detail;if(fatal(f)){observeCondition();throw;}}
            observeCondition();
            if((trace||trace94)&&value!=Truth::Unknown)diagnosticReason="";
            if(trace&&trace->conditionCount<trace->conditions.size()){
                auto& item=trace->conditions[trace->conditionCount++];
                item.node=node;item.parameter=parameter;item.parameterId=parameterId;
                item.page=page;item.function=fn;item.flags=h[0x30];item.runOn=h[0x31];
                item.result=value;item.code=diagnosticCode;
                if(diagnosticReason)std::snprintf(item.reason.data(),item.reason.size(),"%s",diagnosticReason);
            }
            if(trace94&&trace94->conditionCount<trace94->conditions.size()){
                auto& item=trace94->conditions[trace94->conditionCount++];
                item.node=node;item.parameter=parameter;item.parameterId=parameterId;
                item.parameterFormType=parameterFormType;item.context=context;item.contextId=contextId;
                item.contextFormType=contextFormType;item.contextKind=contextKind;
                item.page=page;item.function=fn;item.operatorCode=(h[0x30]>>5)&7;
                item.flags=h[0x30];item.runOn=h[0x31];
                item.observed=observed;item.comparison=comparison;
                item.result=value;item.code=diagnosticCode;
                if(diagnosticReason)std::snprintf(item.reason.data(),item.reason.size(),"%s",diagnosticReason);
            }
            auto& d=r.out.diagnostics;
            if(value==Truth::Unknown){bool duplicate=false;for(unsigned i=0;i<d.unknownCount;++i){const auto& u=d.unknownConditions[i];duplicate=duplicate||(u.function==fn&&u.page==page&&u.parameterId==parameterId);}if(!duplicate&&d.unknownCount<d.unknownConditions.size())d.unknownConditions[d.unknownCount++]={fn,page,parameterId};}
            else ++d.knownConditions;
            terms[count++]={value,(h[0x30]&1)!=0};node=at<A>(h.data(),0);
        }
        return CombatMath::conditionPage(terms.data(),count,true);
    }
    Truth conditions(A pages,ResistanceEp37CandidateTrace* trace=nullptr,
                     ResistanceEp94CandidateTrace* trace94=nullptr){
        if(!contextCount)return Truth::Accepted;
        Section scope(r.out.diagnostics,"CTDA");need(ptr(pages),Code::Context);Truth result=Truth::Accepted;
        for(unsigned page=0;page<contextCount;++page)result=CombatMath::conjunction(result,conditionList(r.get<A>(pages+page*0x58ULL),page,{},trace,trace94));return result;
    }

    const Ep36Policy::Record* ep36Key(A entry,const unsigned char* header,Ep36Candidate* trace) {
        const A owner=at<A>(header,0x28);
        form(owner,Rva::r8ad3720f8dff,0x73);
        const auto id=r.get<unsigned>(owner+0x20);
        need(id!=0,Code::Ep36,"EP36 PERK owner has no FormID");
        if(trace)trace->perk=id;
        const auto* first=std::begin(Ep36Policy::records);
        const auto* last=std::end(Ep36Policy::records);
        const auto owns=[id](const Ep36Policy::Record& row){return row.perk==id;};
        const auto& removed=Ep36Policy::retailRemoved;
        need(std::find(std::begin(removed),std::end(removed),id)==std::end(removed),
             Code::Ep36,"unexpected EP36 entry from a retail PERK with no EP36 effect");
        const auto& overrides=Ep36Policy::retailOverrides;
        if(std::any_of(std::begin(overrides),std::end(overrides),owns)){
            first=std::begin(overrides);
            last=std::end(overrides);
        }
        if(!std::any_of(first,last,owns))return nullptr;
        auto found=ep36OwnerEntries.find(owner);
        if(found==ep36OwnerEntries.end()){
            const auto array=r.block<24>(owner+0xC0);
            const A data=at<A>(array.data(),0);const unsigned count=at<unsigned>(array.data(),0x10);
            need(count&&count<=1024&&ptr(data),Code::Ep36,"EP36 PERK entry array unavailable");
            std::vector<A> entries(count);r.bytes(data,entries.data(),entries.size()*sizeof(A));
            found=ep36OwnerEntries.emplace(owner,std::move(entries)).first;
        }
        need(std::count(found->second.begin(),found->second.end(),entry)==1,
             Code::Ep36,"EP36 entry not unique in owning PERK");
        const A data=at<A>(header,0x18);need(ptr(data),Code::Ep36,"EP36 function data unavailable");
        const auto payload=r.block<0x28>(data);
        const A curve=at<A>(payload.data(),0x20);unsigned curveId=0,avId=0;
        if(curve){form(curve,Rva::r16c5ffd073f9,0x29);curveId=r.get<unsigned>(curve+0x20);need(curveId!=0,Code::Ep36);}
        if(header[0x11]==13||header[0x11]==14){
            const A avif=r.get<A>(data+0x30);need(ptr(avif),Code::Ep36,"EP36 AV operand identity unavailable");
            form(avif,Rva::r7c537a9648c5,0x78);avId=r.get<unsigned>(avif+0x20);need(avId!=0,Code::Ep36);
        }
        const auto bits=at<unsigned>(payload.data(),0x18);
        const Ep36Policy::Record* match=nullptr;
        for(auto candidate=first;candidate!=last;++candidate){
            const auto& row=*candidate;
            if(row.perk!=id||row.rank!=header[8]||row.operation!=header[0x11]||
               row.curve!=curveId||row.av!=avId||(!curve&&row.bits!=bits))continue;
            need(!match,Code::Ep36,"EP36 original effect identity ambiguous");match=&row;
        }
        need(match!=nullptr,Code::Ep36,"EP36 original effect fingerprint changed/unresolved");
        return match;
    }
    bool excludeEp36(A entry,const unsigned char* header,unsigned ordinal,unsigned& curveInputId) {
        Ep36Candidate* trace=nullptr;
        if(ep36Trace){
            need(ep36Trace->count<ep36Trace->candidates.size(),Code::Ep36);
            trace=&ep36Trace->candidates[ep36Trace->count++];trace->ordinal=ordinal;
        }
        const auto* row=ep36Key(entry,header,trace);
        if(!row){if(trace){trace->policy="unlisted runtime source";trace->reason="generic evaluation retained";}return false;}
        if(trace){trace->perk=row->perk;trace->effect=row->effect;}
        if(row->perk==Ep36Policy::retailHellcatPerk){
            if(trace){trace->policy="retail curve";trace->reason="requires target AV or level and loaded CURV";}
            if(ep36Trace)ep36Trace->unresolvedImmunity=true;
            const A data=at<A>(header,0x18);
            need(r.get<A>(data)==base+HudLayout::h9025fb011bd7,Code::Ep36,"retail EP36 curve data type mismatch");
            curveInputId=Ep36Policy::retailHellcatCurveInput;
            return false;
        }
        using Action=Ep36Policy::Action;
        if(row->action==Action::Retain||row->action==Action::PreserveExisting){
            if(trace){trace->policy=row->action==Action::Retain?"retained":"preserved conflict";trace->reason="generic evaluation retained";}
            if(ep36Trace&&row->action==Action::PreserveExisting)++ep36Trace->preserved;
            return false;
        }
        if(row->action==Action::Skip){
            if(trace){trace->policy="scope exclusion";trace->reason="candidate skipped before CTDA/CURV evaluation";}
            if(ep36Trace)++ep36Trace->excluded;return true;
        }
        if(trace){trace->policy=row->action==Action::ZeroGate?"zero-output gate":"potential-zero gate";
            trace->reason="immunity condition/context unresolved";}
        if(ep36Trace)ep36Trace->unresolvedImmunity=true;
        const auto condition=conditions(at<A>(header,0x20));
        if(trace)trace->condition=condition;
        if(condition==Truth::Rejected){
            if(trace)trace->reason="gate CTDA rejected; excluded candidate skipped";
            if(ep36Trace){++ep36Trace->excluded;ep36Trace->unresolvedImmunity=false;}return true;
        }
        const bool confirmed=condition==Truth::Accepted&&row->action==Action::ZeroGate;
        if(ep36Trace){ep36Trace->confirmedImmunity=confirmed;ep36Trace->unresolvedImmunity=!confirmed;}
        const char* reason=confirmed?"excluded zero-output immunity confirmed":
            "excluded potential immunity unresolved; no finite EP36 prediction";
        if(trace)trace->reason=reason;
        throw Failure{Code::Ep36,reason};
    }
    struct Effects {std::array<CombatMath::RangeEffect,64> rows{};unsigned count=0;};
    Effects effects(unsigned index,const char* name,Estimate* monitor=nullptr,bool evaluateActorCurves=false,
                    A curveActor=0,ResistanceEp37Trace* trace=nullptr,
                    ResistanceEp94Trace* trace94=nullptr){
        if(index==37&&trace){*trace={};trace->captured=true;}
        const std::uint32_t trace94Type=trace94?trace94->typeId:0;
        if(index==94&&trace94){*trace94={};trace94->captured=true;trace94->typeId=trace94Type;}
        ResistanceEp37CandidateTrace* activeCandidate=nullptr;
        ResistanceEp94CandidateTrace* activeCandidate94=nullptr;
        if(index==167){r.ep.started=true;r.ep.base=base;r.ep.player=source;r.ep.target=target;r.ep.weapon=weapon;r.ep.instance=instance;r.epObserve([](EpTrace& t){t.entries.reserve(64);});}
        auto stage=[&](const char* value){if(index==167)r.epStage(value);};
        auto finished=[&](const CombatMath::RangeEffect& e){if(index==167)r.epObserve([&](EpTrace& t){if(t.active<t.entries.size()){auto& entry=t.entries[t.active];entry.effect=e;entry.finished=true;entry.reason=e.condition==CombatMath::Condition::Rejected?"conditions rejected":(CombatMath::identityEffect(e)?"proven identity":(e.condition==CombatMath::Condition::Unknown?"CTDA result Unknown":(!entry.constant?"nonconstant CURV not evaluated":(!std::isfinite(e.actorValue)&&e.actorValuePresent&&(e.operation==CombatMath::EntryOperation::AddActorValue||e.operation==CombatMath::EntryOperation::MultiplyOnePlusActorValue)?"AV unavailable":""))));}t.active=noAvCall;});};
        try {
        stage("descriptor/name");
        Section scope(r.out.diagnostics,index==167?"EP167":"EP candidates");if(index==167)r.out.diagnostics.epStartReads=r.out.reads;
        const auto d=r.block<32>(base+Rva::r6a0dbf562da1+index*32ULL);need(d[8]==contextCount&&image(at<A>(d.data(),0)),Code::Context);
        std::vector<char> text(std::strlen(name)+1);r.bytes(at<A>(d.data(),0),text.data(),text.size());need(std::memcmp(name,text.data(),text.size())==0,Code::Context);
        stage("EP owner/table");const A holder=r.get<A>(effectOwner+0x748);need(ptr(holder),Code::Context);const A owner=r.get<A>(holder+8);need(ptr(owner),Code::Context);const A table=r.get<A>(owner+0x440);Effects out{};
        auto absent=[&]{if(monitor&&index==167)for(auto& v:monitor->categories)if(v.state==AvObservation::NotRead)v.state=AvObservation::NotCandidate;};
        if(!table){absent();if(index==36&&ep36Trace)ep36Trace->complete=true;if(index==167)r.ep.complete=true;if(index==37&&trace)trace->complete=true;
            if(index==94&&trace94)trace94->complete=true;return out;}
        stage("EP candidate list");need(ptr(table),Code::Context);const auto sh=r.block<24>(table+index*24ULL);const A list=at<A>(sh.data(),0);out.count=at<unsigned>(sh.data(),16);if(index==167)r.ep.advertised=out.count;need(out.count<=out.rows.size()&&(!out.count||ptr(list)),Code::Context);
        if(index==37&&trace){trace->advertised=out.count;trace->truncated=out.count>trace->candidates.size();}
        if(index==94&&trace94){
            trace94->advertised=out.count;trace94->truncated=out.count>out.rows.size();
            trace94->candidates.clear();if(!trace94->truncated)trace94->candidates.resize(out.count);
        }
        unsigned retained=0;
        for(unsigned i=0;i<out.count;++i){
            if(index==37&&trace)activeCandidate=i<trace->candidates.size()?&trace->candidates[i]:nullptr;
            if(index==94&&trace94)activeCandidate94=i<trace94->candidates.size()?&trace94->candidates[i]:nullptr;
            if(index==167){r.ep.active=noAvCall;r.epObserve([&](EpTrace& t){t.entries.emplace_back();t.active=static_cast<unsigned>(t.entries.size()-1);t.entries.back().ordinal=i;});}
            stage("entry pointer/header");
            const A p=r.get<A>(list+i*8ULL);need(ptr(p),Code::Context);const auto h=r.block<0x30>(p);
            if(activeCandidate){activeCandidate->entry=p;activeCandidate->owner=at<A>(h.data(),0x28);
                activeCandidate->functionData=0;activeCandidate->contextPages=0;activeCandidate->curve=0;
                activeCandidate->operation=h[0x11];activeCandidate->contextCount=h[0x12];activeCandidate->flags=h[0x13];}
            if(activeCandidate94){activeCandidate94->entry=p;activeCandidate94->owner=at<A>(h.data(),0x28);
                activeCandidate94->functionData=0;activeCandidate94->contextPages=0;activeCandidate94->curve=0;activeCandidate94->avif=0;
                activeCandidate94->operation=h[0x11];activeCandidate94->contextCount=h[0x12];activeCandidate94->flags=h[0x13];}
            if(index==167)r.epObserve([&](EpTrace& t){if(t.active<t.entries.size()){auto& e=t.entries[t.active];e.address=p;e.owner=at<A>(h.data(),0x28);e.operation=h[0x11];}});
            stage("entry identity/flags/operation");
            need(at<A>(h.data(),0)==base+Rva::r069f5a861d99&&h[0x10]==index&&h[0x12]==contextCount&&h[0x13]==0,Code::Context);
            unsigned ep36CurveInput=0;
            if(index==36&&excludeEp36(p,h.data(),i,ep36CurveInput))continue;
            if(index==167&&monitor){
                const A perkOwner=at<A>(h.data(),0x28);
                if(perkOwner){
                    bool ignored=false;
                    try{
                        form(perkOwner,Rva::r8ad3720f8dff,0x73);
                        ignored=ep167IgnoredLastShotPerk(r.get<unsigned>(perkOwner+0x20));
                    }catch(const Failure& f){if(fatal(f))throw;}
                    if(ignored){
                        r.epObserve([](EpTrace& t){if(t.active<t.entries.size()){t.entries.pop_back();t.active=noAvCall;}});
                        monitor->assumptions|=H06;
                        continue;
                    }
                }
            }
            auto& e=out.rows[retained++];
            const auto op=static_cast<CombatMath::EntryOperation>(h[0x11]);
            const bool supportedOperation=h[0x11]==1||h[0x11]==2||h[0x11]==3||h[0x11]==5||
                h[0x11]==6||h[0x11]==7||h[0x11]==14;
            if(index!=37&&index!=94)need(supportedOperation,Code::Context);
            stage("function data/scalar");const A data=r.get<A>(p+0x18);need(ptr(data),Code::Context);const auto dataBytes=r.block<0x28>(data);
            if(activeCandidate){activeCandidate->functionData=data;activeCandidate->contextPages=at<A>(h.data(),0x20);
                activeCandidate->storedScalar=at<float>(dataBytes.data(),0x18);activeCandidate->curve=at<A>(dataBytes.data(),0x20);}
            if(activeCandidate94){activeCandidate94->functionData=data;activeCandidate94->contextPages=at<A>(h.data(),0x20);
                activeCandidate94->storedScalar=at<float>(dataBytes.data(),0x18);activeCandidate94->curve=at<A>(dataBytes.data(),0x20);
                activeCandidate94->avif=at<A>(dataBytes.data(),0x30);}
            if(index==167)r.epObserve([&](EpTrace& t){if(t.active<t.entries.size()){auto& row=t.entries[t.active];row.storedScalar=at<float>(dataBytes.data(),0x18);row.curve=at<A>(dataBytes.data(),0x20);}});
            e.operation=op;e.evaluatedValue=at<float>(dataBytes.data(),0x18);need(std::isfinite(e.evaluatedValue),Code::Context);
            const A curve=at<A>(dataBytes.data(),0x20);
            const bool constant=curve==0;
            if(index==167)r.epObserve([&](EpTrace& t){if(t.active<t.entries.size()){auto& row=t.entries[t.active];row.constant=constant;row.curve=at<A>(dataBytes.data(),0x20);row.effect=e;}});
            Truth c=Truth::Unknown;bool conditionDone=false;
            if(index==37||index==94||ep36CurveInput){
                stage("CTDA/RunOn");
                c=conditions(at<A>(h.data(),0x20),activeCandidate,activeCandidate94);
                e.condition=c==Truth::Accepted?CombatMath::Condition::Matched:
                    (c==Truth::Rejected?CombatMath::Condition::Rejected:CombatMath::Condition::Unknown);
                conditionDone=true;
                if(ep36CurveInput){
                    if(ep36Trace)ep36Trace->candidates[ep36Trace->count-1].condition=c;
                    need(c!=Truth::Unknown,Code::Ep36,"retail EP36 curve condition unresolved");
                    if(c==Truth::Rejected&&ep36Trace)ep36Trace->unresolvedImmunity=false;
                }
                if(e.condition==CombatMath::Condition::Rejected){
                    if(activeCandidate){activeCandidate->condition=e.condition;activeCandidate->code=Code::Ready;
                        activeCandidate->actorValuePresent=false;activeCandidate->evaluatedValue=missing;
                        std::snprintf(activeCandidate->reason.data(),activeCandidate->reason.size(),"CTDA rejected");}
                    if(trace){++trace->rejected;trace->visited=i+1;}
                    if(activeCandidate94){activeCandidate94->condition=e.condition;activeCandidate94->code=Code::Ready;
                        activeCandidate94->actorValuePresent=false;activeCandidate94->evaluatedValue=missing;
                        std::snprintf(activeCandidate94->reason.data(),activeCandidate94->reason.size(),"CTDA rejected");}
                    if(trace94){++trace94->rejected;trace94->visited=i+1;}
                    finished(e);continue;
                }
            }
            if((index==37||index==94)&&!supportedOperation)
                throw Failure{Code::Context,"entry-point operation unsupported"};
            bool curveEvaluated=false;
            if((evaluateActorCurves||ep36CurveInput)&&curve){
                stage("CURV");
                const A inputAvif=r.get<A>(data+0x28);float input=0;
                if(ep36CurveInput&&inputAvif){
                    form(inputAvif,Rva::r7c537a9648c5,0x78);
                    need(r.get<unsigned>(inputAvif+0x20)==ep36CurveInput,Code::Ep36,"retail EP36 curve input identity mismatch");
                }
                const A actor=ep36CurveInput?effectOwner:curveActor;
                if(inputAvif){

                    input=av(actor,inputAvif);
                }else{
                    std::vector<A> chain;input=static_cast<float>(actorLevel(actor,0,chain));
                }
                need(std::isfinite(input),Code::Resistance,"entry-point CURV input nonfinite");
                const auto evaluated=evaluateCurve(r,base,curve,input);
                need(evaluated.ready||(!ep36CurveInput&&evaluated.notLoaded),ep36CurveInput?Code::Ep36:Code::Resistance,"entry-point CURV unresolved");
                if(evaluated.ready)e.evaluatedValue=evaluated.value;
                if(ep36CurveInput&&ep36Trace){
                    ep36Trace->unresolvedImmunity=false;
                    ep36Trace->candidates[ep36Trace->count-1].reason=inputAvif?
                        "target AV and loaded CURV evaluated":"target level and loaded CURV evaluated";
                }
                if(activeCandidate94){activeCandidate94->curveInput=input;activeCandidate94->curveFallback=evaluated.notLoaded;}
                curveEvaluated=true;
            }
            if(op==CombatMath::EntryOperation::AddActorValue||op==CombatMath::EntryOperation::MultiplyOnePlusActorValue){
                stage("AV operand");
                const A a=r.get<A>(data+0x30);e.actorValuePresent=a!=0;if(a){
                    if(index==167)r.epObserve([&](EpTrace& t){if(t.active<t.entries.size())t.entries[t.active].avif=a;});
                    CategoryAv* watched=nullptr;
                    if(monitor&&index==167){
                        form(a,Rva::r7c537a9648c5,0x78);const auto id=r.get<unsigned>(a+0x20);
                        for(auto& v:monitor->categories)if(v.id==id){watched=&v;break;}
                    }
                    try{e.actorValue=av(effectOwner,a);if(watched){watched->value=e.actorValue;watched->state=e.actorValue==0?AvObservation::ReadZero:AvObservation::ReadNonzero;}}
                    catch(const Failure& f){
                        if(fatal(f))throw;
                        if(index!=167)throw;
                        if(watched){

                            watched->state=AvObservation::AssumedZeroUnavailable;watched->value=missing;
                            e.actorValue=0;monitor->assumptions|=H04;
                        }
                    }
                }
            }
            if(activeCandidate){activeCandidate->evaluatedValue=e.evaluatedValue;
                activeCandidate->actorValuePresent=(op==CombatMath::EntryOperation::AddActorValue||
                    op==CombatMath::EntryOperation::MultiplyOnePlusActorValue)&&e.actorValuePresent;
                activeCandidate->actorValue=e.actorValue;
                activeCandidate->curveEvaluated=curveEvaluated;}
            if(activeCandidate94){activeCandidate94->evaluatedValue=e.evaluatedValue;
                activeCandidate94->actorValuePresent=(op==CombatMath::EntryOperation::AddActorValue||
                    op==CombatMath::EntryOperation::MultiplyOnePlusActorValue)&&e.actorValuePresent;
                activeCandidate94->actorValue=e.actorValue;activeCandidate94->curveEvaluated=curveEvaluated;}

            if(constant&&CombatMath::identityEffect(e)){finished(e);
                if(activeCandidate){activeCandidate->condition=e.condition;activeCandidate->code=Code::Ready;
                    std::snprintf(activeCandidate->reason.data(),activeCandidate->reason.size(),"%s",
                        e.condition==CombatMath::Condition::Unknown?"proven identity with unresolved CTDA":"proven identity");}
                if(activeCandidate94){activeCandidate94->condition=e.condition;activeCandidate94->code=Code::Ready;
                    std::snprintf(activeCandidate94->reason.data(),activeCandidate94->reason.size(),"%s",
                        e.condition==CombatMath::Condition::Unknown?"proven identity with unresolved CTDA":"proven identity");}
                if(index==37&&trace){
                    if(e.condition==CombatMath::Condition::Matched)++trace->matched;
                    else ++trace->unknown;
                    trace->visited=i+1;
                }
                if(index==94&&trace94){
                    if(e.condition==CombatMath::Condition::Matched)++trace94->matched;
                    else ++trace94->unknown;
                    trace94->visited=i+1;
                }
                continue;}
            stage("CTDA/RunOn");
            if(!conditionDone){
                c=conditions(at<A>(h.data(),0x20),activeCandidate,activeCandidate94);
                e.condition=c==Truth::Accepted?CombatMath::Condition::Matched:(c==Truth::Rejected?CombatMath::Condition::Rejected:CombatMath::Condition::Unknown);
            }
            if(monitor&&c!=Truth::Rejected&&e.actorValuePresent&&
               (op==CombatMath::EntryOperation::AddActorValue||op==CombatMath::EntryOperation::MultiplyOnePlusActorValue)&&!std::isfinite(e.actorValue))note(*monitor,Code::Av);
            if(!constant&&!curveEvaluated)e.evaluatedValue=missing;
            finished(e);
            if(activeCandidate){
                activeCandidate->condition=e.condition;activeCandidate->evaluatedValue=e.evaluatedValue;
                activeCandidate->actorValuePresent=(op==CombatMath::EntryOperation::AddActorValue||
                    op==CombatMath::EntryOperation::MultiplyOnePlusActorValue)&&e.actorValuePresent;
                activeCandidate->actorValue=e.actorValue;
                activeCandidate->curveEvaluated=curveEvaluated;
                if(e.condition==CombatMath::Condition::Rejected){activeCandidate->code=Code::Ready;
                    std::snprintf(activeCandidate->reason.data(),activeCandidate->reason.size(),"CTDA rejected");}
                else if(!std::isfinite(e.evaluatedValue)){activeCandidate->code=Code::Penetration;
                    std::snprintf(activeCandidate->reason.data(),activeCandidate->reason.size(),"entry-point value/CURV unavailable");}
                else if(e.condition==CombatMath::Condition::Unknown){activeCandidate->code=Code::Penetration;
                    std::snprintf(activeCandidate->reason.data(),activeCandidate->reason.size(),"CTDA/RunOn unresolved");}
                else {activeCandidate->code=Code::Ready;
                    std::snprintf(activeCandidate->reason.data(),activeCandidate->reason.size(),"CTDA matched; value ready");}
                if(activeCandidate->owner){
                    try{
                        const auto ownerHeader=r.block<0x28>(activeCandidate->owner);
                        if(at<A>(ownerHeader.data(),0)==base+Rva::r8ad3720f8dff&&ownerHeader[0x26]==0x73)
                            activeCandidate->ownerId=at<unsigned>(ownerHeader.data(),0x20);
                    }catch(const Failure& f){if(fatal(f))throw;}
                }
                if(index==37&&trace){
                    if(e.condition==CombatMath::Condition::Matched)++trace->matched;
                    else if(e.condition==CombatMath::Condition::Rejected)++trace->rejected;
                    else ++trace->unknown;
                    trace->visited=i+1;
                }
            }
            if(activeCandidate94){
                activeCandidate94->condition=e.condition;activeCandidate94->evaluatedValue=e.evaluatedValue;
                activeCandidate94->actorValuePresent=(op==CombatMath::EntryOperation::AddActorValue||
                    op==CombatMath::EntryOperation::MultiplyOnePlusActorValue)&&e.actorValuePresent;
                activeCandidate94->actorValue=e.actorValue;
                activeCandidate94->curveEvaluated=curveEvaluated;
                if(!std::isfinite(e.evaluatedValue)){activeCandidate94->code=Code::Ep94;
                    std::snprintf(activeCandidate94->reason.data(),activeCandidate94->reason.size(),"entry-point value/CURV unavailable");}
                else if(e.condition==CombatMath::Condition::Unknown){activeCandidate94->code=Code::Ep94;
                    const char* conditionReason="CTDA/RunOn unresolved";
                    for(unsigned conditionIndex=0;conditionIndex<activeCandidate94->conditionCount;++conditionIndex){
                        const auto& condition=activeCandidate94->conditions[conditionIndex];
                        if(condition.result==Truth::Unknown&&condition.reason[0]){conditionReason=condition.reason.data();break;}
                    }
                    std::snprintf(activeCandidate94->reason.data(),activeCandidate94->reason.size(),"%s",conditionReason);}
                else {activeCandidate94->code=Code::Ready;
                    std::snprintf(activeCandidate94->reason.data(),activeCandidate94->reason.size(),"CTDA matched; value ready");}
                if(activeCandidate94->owner){
                    try{
                        const auto ownerHeader=r.block<0x28>(activeCandidate94->owner);
                        if(at<A>(ownerHeader.data(),0)==base+Rva::r8ad3720f8dff&&ownerHeader[0x26]==0x73)
                            activeCandidate94->ownerId=at<unsigned>(ownerHeader.data(),0x20);
                    }catch(const Failure& f){if(fatal(f))throw;}
                }
                if(index==94&&trace94){
                    if(e.condition==CombatMath::Condition::Matched)++trace94->matched;
                    else if(e.condition==CombatMath::Condition::Rejected)++trace94->rejected;
                    else ++trace94->unknown;
                    trace94->visited=i+1;
                }
            }
        }
        if(index==167){r.ep.complete=true;r.epStage("complete");}
        if(index==37&&trace)trace->complete=true;
        if(index==94&&trace94)trace94->complete=true;
        if(index==36&&ep36Trace)ep36Trace->complete=true;
        out.count=retained;absent();return out;
        }catch(const Failure& f){
            if(activeCandidate&&activeCandidate->code==Code::Starting){activeCandidate->code=f.code;
                std::snprintf(activeCandidate->reason.data(),activeCandidate->reason.size(),"%s",f.detail?f.detail:reason(f.code));}
            if(activeCandidate94&&activeCandidate94->code==Code::Starting){activeCandidate94->code=f.code;
                std::snprintf(activeCandidate94->reason.data(),activeCandidate94->reason.size(),"%s",f.detail?f.detail:reason(f.code));}
            if(index==37&&trace){trace->complete=false;trace->code=f.code;
                std::snprintf(trace->reason.data(),trace->reason.size(),"%s",f.detail?f.detail:reason(f.code));}
            if(index==94&&trace94){trace94->complete=false;trace94->code=f.code;
                std::snprintf(trace94->reason.data(),trace94->reason.size(),"%s",f.detail?f.detail:reason(f.code));}
            if(index==167)r.epObserve([&](EpTrace& t){t.error=f.code;t.reason=f.detail?f.detail:reason(f.code);if(t.active<t.entries.size()){auto& e=t.entries[t.active];e.error=f.code;e.reason=t.reason;}});throw;
        }
    }
    ResistanceProbe resistance(A avif,const Effects& penetration,bool penetrationReady,ResistanceEp37Trace* trace=nullptr){
        const auto cached=resistances.find(avif);if(cached!=resistances.end())return cached->second;
        ResistanceProbe out{};
        ResistanceStage stage=ResistanceStage::Applicability;
        try {
            if(!avif){
                out.bypass=true;out.kind=ResistanceKind::Bypass;out.before=out.after=0;out.scale=1;
                out.mode=ArmorMode::Percentage;out.code=Code::Ready;resistances.emplace(avif,out);return out;
            }
            stage=ResistanceStage::TypeResistanceAv;
            resistanceStep(out.trace,stage,ResistanceObservation::Ready,Code::Ready,static_cast<float>(avif),"type +38 resistance AVIF present");
            stage=ResistanceStage::AvifIdentity;
            form(avif,Rva::r7c537a9648c5,0x78);
            resistanceStep(out.trace,stage,ResistanceObservation::Ready,Code::Ready,static_cast<float>(avif),"AVIF form identity verified");
            stage=ResistanceStage::Family;
            auto bank=[&](A offset){const A value=r.get<A>(base+Rva::r5982057c43f6+offset);return value&&value==avif;};
            if(bank(0x0A0))out.kind=ResistanceKind::Physical;
            else if(bank(0x2C8))out.kind=ResistanceKind::Fire;
            else if(bank(0x2D8))out.kind=ResistanceKind::Frost;
            else if(bank(0x300))out.kind=ResistanceKind::Energy;
            else if(bank(0x2D0))out.kind=ResistanceKind::Electric;
            else if(bank(0x2E8))out.kind=ResistanceKind::RadiationIngestion;
            else if(bank(0x2F0))out.kind=ResistanceKind::RadiationExposure;
            else if(bank(0x180))out.kind=ResistanceKind::Poison;
            else out.kind=ResistanceKind::Percentage;
            out.power=out.kind!=ResistanceKind::Percentage;
            resistanceStep(out.trace,stage,ResistanceObservation::Ready,Code::Ready,static_cast<float>(out.kind),"resistance family selected from AV bank");
            stage=ResistanceStage::ArmorMode;
            const unsigned flags=r.get<unsigned>(avif+0x1DC),valueKind=r.get<unsigned>(avif+0x1E4);
            out.mode=CombatMath::armorModeFromAvInfo(flags,valueKind,out.power);
            resistanceStep(out.trace,stage,ResistanceObservation::Ready,Code::Ready,out.mode==ArmorMode::Power?1.0f:0.0f,out.mode==ArmorMode::Power?"power formula":"percentage fallback");
            stage=ResistanceStage::ArmorParameters;
            if(out.power){
                A group=0;
                switch(out.kind){
                case ResistanceKind::Physical:group=Rva::r3953284b349e;break;
                case ResistanceKind::Fire:group=Rva::rc9190463127c;break;
                case ResistanceKind::Frost:group=Rva::r4008592b83d0;break;
                case ResistanceKind::Energy:group=Rva::r889ecf5e3e05;break;
                case ResistanceKind::Electric:group=Rva::r3a86c17fb597;break;
                case ResistanceKind::RadiationIngestion:
                case ResistanceKind::RadiationExposure:group=Rva::rc4140e2f87ea;break;
                case ResistanceKind::Poison:group=Rva::r85a4e74bce81;break;
                default:break;
                }
                need(group,Code::Resistance,"known resistance family has no parameter group");
                const auto p=r.block<0xE0>(base+group);
                out.parameters.damageFactor=at<float>(p.data(),0x00);
                out.parameters.damageBase=at<float>(p.data(),0x20);
                out.parameters.armorFactor=at<float>(p.data(),0x40);
                out.parameters.armorBase=at<float>(p.data(),0x60);
                out.parameters.exponent=at<float>(p.data(),0x80);
                out.parameters.maxReduction=at<float>(p.data(),0xA0);
                out.parameters.minReduction=at<float>(p.data(),0xC0);
                if(out.kind==ResistanceKind::RadiationExposure)
                    out.parameters.squarePower=setting(Rva::rcb61d2fbc584,"bDoubleResistRads",true)!=0;
                for(float v:{out.parameters.damageFactor,out.parameters.damageBase,out.parameters.armorFactor,out.parameters.armorBase,out.parameters.exponent,out.parameters.maxReduction,out.parameters.minReduction})
                    need(std::isfinite(v),Code::Resistance,"armor parameter nonfinite");
                need(out.parameters.minReduction>=0&&out.parameters.maxReduction<=1&&out.parameters.minReduction<=out.parameters.maxReduction,Code::Resistance,"armor reduction clamp invalid");
                resistanceStep(out.trace,stage,ResistanceObservation::Ready,Code::Ready,out.parameters.armorFactor,"seven armor parameters decoded");
            }else resistanceStep(out.trace,stage,ResistanceObservation::NotApplicable,Code::Ready,missing,"percentage fallback does not use seven armor parameters");
            stage=ResistanceStage::GateResistanceLevel;
            Code gateError=Code::Ready;out.gate=resistanceGate(gateError);
            const auto gateCode=out.gate==Truth::Accepted||out.gate==Truth::Rejected?Code::Ready:(gateError==Code::Ready?Code::Resistance:gateError);
            resistanceStep(out.trace,stage,out.gate==Truth::Unknown?failed(gateCode):ResistanceObservation::Ready,
                gateCode,
                out.gate==Truth::Accepted?1.0f:(out.gate==Truth::Rejected?0.0f:missing),
                out.gate==Truth::Accepted?"normalized branch":(out.gate==Truth::Rejected?"target AV fallback":"gate unresolved"));
            if(out.gate==Truth::Rejected){
                stage=ResistanceStage::TargetAvFallback;
                out.before=av(target,avif);out.scale=1;
                resistanceStep(out.trace,stage,observed(out.before),Code::Ready,out.before,"target AV getter fallback");
            }else if(out.gate==Truth::Accepted){
                stage=ResistanceStage::NormalizedLevel;
                const unsigned level=normalizedResistanceLevel(out);
                resistanceStep(out.trace,stage,observed(static_cast<float>(level)),Code::Ready,static_cast<float>(level),
                    "normalized level interpolated; target then source EP208 CTDA/operations folded; target clamp applied");
                stage=ResistanceStage::PrimaryTemplate;
                const A primaryOwner=r.get<A>(target+0xC0);need(ptr(primaryOwner),Code::Resistance,"target primary resistance owner unavailable");
                const float primary=templateResistance(primaryOwner+0x210,avif,level);
                resistanceStep(out.trace,stage,observed(primary),Code::Ready,primary,"target+C0/+210 primary template");
                stage=ResistanceStage::SecondaryTemplate;
                const A secondaryOwner=r.get<A>(target+0x7A8);
                const float secondary=secondaryOwner?templateResistance(secondaryOwner+0xD0,avif,level):0.0f;
                resistanceStep(out.trace,stage,secondaryOwner?observed(secondary):ResistanceObservation::Zero,Code::Ready,secondary,secondaryOwner?"target+7A8/+D0 secondary template":"secondary owner null; native contribution zero");
                float templates=primary+secondary;need(std::isfinite(templates),Code::Resistance);
                stage=ResistanceStage::MatchingEffects;
                const float effects=matchingEffectResistance(avif,level,templates,out.trace);
                resistanceStep(out.trace,stage,observed(effects),Code::Ready,effects,"matching active-effect contribution");
                stage=ResistanceStage::EquipmentContribution;
                const float equipment=equipmentResistanceContribution(avif,level,out.trace);
                resistanceStep(out.trace,stage,observed(equipment),Code::Ready,equipment,"equipment contribution");
                stage=ResistanceStage::SourceScale;
                out.scale=selectedScale();
                resistanceStep(out.trace,stage,observed(out.scale),Code::Ready,out.scale,"target-side scale");
                stage=ResistanceStage::BeforeEp37;
                const auto effective=CombatMath::effectiveResistance({primary,secondary,effects,equipment,out.scale});
                need(static_cast<bool>(effective),Code::Resistance,"normalized effective resistance unresolved");out.before=effective.value;
                resistanceStep(out.trace,stage,observed(out.before),Code::Ready,out.before,"normalized effective resistance before EP37");
            }else{
                throw Failure{gateError==Code::Read?Code::Read:Code::Resistance,"resistance gate unresolved"};
            }
            stage=ResistanceStage::BeforeEp37;
            resistanceStep(out.trace,stage,observed(out.before),Code::Ready,out.before,"effective resistance before EP37");
            stage=ResistanceStage::Ep37Candidates;
            if(!penetrationReady){
                out.after=missing;out.code=Code::Penetration;
                resistanceStep(out.trace,stage,ResistanceObservation::Unknown,Code::Penetration,missing,"EP37 candidate list unavailable");
            }else{
                resistanceStep(out.trace,stage,penetration.count?ResistanceObservation::Ready:ResistanceObservation::Zero,Code::Ready,static_cast<float>(penetration.count),penetration.count?"EP37 candidates evaluated":"no EP37 candidates; identity");
                stage=ResistanceStage::Ep37Fold;
                const auto folded=CombatMath::predictEntryPoint(out.before,penetration.rows.data(),penetration.count,true);
                if(trace&&!trace->foldCaptured){
                    trace->seed=out.before;trace->result=folded.value;trace->foldError=folded.error;
                    trace->foldCaptured=true;trace->code=folded?Code::Ready:Code::Penetration;
                    if(!folded)std::snprintf(trace->reason.data(),trace->reason.size(),"%s",CombatMath::reason(folded.error));
                }
                const char* foldReason="EP37 fold unresolved";
                switch(folded.error){
                case CombatMath::Error::UnknownCondition:foldReason="EP37 CTDA/RunOn unresolved";break;
                case CombatMath::Error::UnsupportedOperation:foldReason="EP37 operation unsupported";break;
                case CombatMath::Error::IncompleteEffectList:foldReason="EP37 candidate list incomplete";break;
                case CombatMath::Error::NonfiniteResult:foldReason="EP37 folded value nonfinite";break;
                case CombatMath::Error::InvalidInput:foldReason="EP37 candidate value unavailable";break;
                default:break;
                }
                need(static_cast<bool>(folded),Code::Penetration,foldReason);
                out.after=folded.value;out.ep37Applied=penetration.count!=0;out.code=Code::Ready;
                resistanceStep(out.trace,stage,observed(out.after),Code::Ready,out.after,penetration.count?"EP37 ordered fold":"EP37 empty identity");
            }
        }catch(const Failure& f){
            resistanceFailure(out.trace,stage,f);
            if(fatal(f))throw;out.code=f.code==Code::Read?Code::Read:(f.code==Code::Penetration?Code::Penetration:Code::Resistance);
            out.before=out.after=missing;out.scale=missing;
        }
        resistances.emplace(avif,out);return out;
    }
};
void invalidate(Snapshot& s,Code c){
    s.additive={missing,c};s.multiplicative={missing,c};
    s.mSeed={missing,c};s.sourceScale={missing,c};s.sourceScaleCondition=Truth::Unknown;s.sourceScaleSelector=-1;
    invalidateDamage(s,c);
}

A body(Query& q){
    auto& r=q.r;const A vt=r.get<A>(q.target);need(q.image(vt)&&r.get<A>(vt+0x580)==q.base+Rva::r10407bdd0815,Code::Part,"unverified body-provider getter");
    A provider=0;const A extra=r.get<A>(q.target+0xA0);
    if(extra){
        need(ptr(extra),Code::Part);const auto h=r.block<24>(extra+0x10);const A begin=at<A>(h.data(),0),end=at<A>(h.data(),8),cap=at<A>(h.data(),16);
        need(end>=begin&&cap>=end&&(end-begin)%16==0&&(end-begin)/16<=512&&(! (end-begin)||ptr(begin)),Code::Part);
        unsigned previous=0;bool first=true;
        for(A a=begin;a<end;a+=16){const auto row=r.block<16>(a);const auto kind=at<unsigned short>(row.data(),0);need(first||kind>previous,Code::Part);first=false;previous=kind;
            if(kind==0xB7){const A payload=at<A>(row.data(),8);need(ptr(payload),Code::Part);const A data=r.get<A>(payload+0x10);need(ptr(data),Code::Part);provider=r.get<A>(data+0x18);}}
    }
    if(!provider)provider=r.get<A>(q.target+0x7A8);
    if(!provider){const A npc=r.get<A>(q.target+0xC0);need(ptr(npc)&&r.get<unsigned char>(npc+0x26)==0x3D,Code::Part);provider=r.get<A>(npc+0x228);}
    need(ptr(provider)&&r.get<A>(provider)==q.base+Rva::rbb12cb991125,Code::Part,"unverified TESRace body provider");const A b=r.get<A>(provider+0x478);
    if(!b)return 0;need(ptr(b)&&r.get<A>(b)==q.base+Rva::r3ddcf1f3eb52,Code::Part,"BPTD identity");return b;
}
std::vector<A> activeEffects(Query& q){
    auto& r=q.r;const A vt=r.get<A>(q.target+0xE0);need(q.image(vt)&&r.get<A>(vt+0x50)==q.base+Rva::r1b7446f0725e,Code::TargetState,"active-effect getter");
    const A holder=r.get<A>(q.target+0x748);if(!holder)return {};need(ptr(holder),Code::TargetState);
    const A owner=r.get<A>(holder+8);if(!owner)return {};need(ptr(owner),Code::TargetState);
    const auto h=r.block<16>(owner+0x250);const A begin=at<A>(h.data(),0),end=at<A>(h.data(),8);
    need(end>=begin&&(end-begin)%8==0&&(end-begin)/8<=256&&(!(end-begin)||ptr(begin)),Code::TargetState,"active-effect vector");

    std::vector<A> result(static_cast<std::size_t>((end-begin)/8));
    if(!result.empty())r.bytes(begin,result.data(),result.size()*8);
    r.out.diagnostics.activeEffects=static_cast<unsigned>(result.size());return result;
}
bool status(Query& q,unsigned index,const std::vector<A>& effects){
    auto& r=q.r;constexpr std::array<A,4> globals{Rva::rbcad49291fce,Rva::rd6ea520c6c1f,Rva::r2d490f48fd15,Rva::r877929c03d91};
    A filter=r.get<A>(q.base+globals[index]);
    if(index==3){if(!filter)return false;need(ptr(filter),Code::TargetState);filter=r.get<A>(filter+0x58);if(!filter)return false;}
    for(A effect:effects){if(!effect)continue;need(ptr(effect),Code::TargetState);
        if(index==3){
            if((r.get<unsigned>(effect+0x7C)&0x40000)||r.get<A>(effect+0x38)!=filter)continue;
            const A item=r.get<A>(effect+0x40);need(ptr(item),Code::TargetState);const A magic=r.get<A>(item+0x68);
            if(magic!=r.get<A>(q.base+Rva::r99f02e4ca7f8))return true;
        }else{
            const A item=r.get<A>(effect+0x40);if(!item)continue;need(ptr(item),Code::TargetState);const A magic=r.get<A>(item+0x68);if(!magic)continue;need(ptr(magic)&&q.image(r.get<A>(magic)),Code::TargetState);
            const float magnitude=r.get<float>(effect+0x74);need(std::isfinite(magnitude),Code::TargetState);
            if(magnitude<=0&&r.get<unsigned>(magic+0x124)!=1)continue;
            if(r.get<unsigned>(magic+0x100)==0x2D&&(!filter||r.get<A>(magic+0xA8)==filter))return true;
        }
    }
    return false;
}
bool crippled(Query& q,A bptd){
    if(!bptd)return false;if(q.slot(q.target,Rva::r49f22033cc83)>0)return false;
    const auto parts=q.r.block<26*8>(bptd+0x78);bool unknown=false;
    for(unsigned i=0;i<26;++i){const A part=at<A>(parts.data(),i*8);if(!part)continue;need(ptr(part),Code::TargetState);const A av=q.r.get<A>(part+0x120);if(!av)continue;
        try{if(q.av(q.target,av)<=0)return true;}catch(const Failure& f){if(fatal(f))throw;unknown=true;}}
    need(!unknown,Code::TargetState,"crippled limb AV unknown");return false;
}
unsigned stringLength(Query& q,A field){
    A value=q.r.get<A>(field);if(!value)return 0;std::array<A,8> seen{};unsigned depth=0;
    while(true){need(ptr(value)&&depth<seen.size()&&std::find(seen.begin(),seen.begin()+depth,value)==seen.begin()+depth,Code::TargetState);seen[depth++]=value;
        if(!(q.r.get<unsigned>(value+8)&0x4000))return q.r.get<unsigned>(value+0x10);value=q.r.get<A>(value+0x10);}
}
unsigned crippledCount(Query& q,A bptd){
    if(!bptd)return 0;const auto parts=q.r.block<26*8>(bptd+0x78);const auto allowed=q.r.block<16*4>(q.base+Rva::r2cedbcf04025);
    std::vector<A> counted;
    for(unsigned i=0;i<26;++i){const A part=at<A>(parts.data(),i*8);if(!part)continue;need(ptr(part),Code::TargetState);
        if(!stringLength(q,part+8))continue;const A av=q.r.get<A>(part+0x120);if(!av||q.r.get<unsigned>(av+0x1E4)!=5)continue;
        const unsigned canonical=q.r.get<unsigned char>(part+0x139);bool eligible=false;for(unsigned j=0;j<16;++j)eligible=eligible||at<unsigned>(allowed.data(),j*4)==canonical;
        if(eligible&&std::find(counted.begin(),counted.end(),av)==counted.end()&&q.av(q.target,av)<=0)counted.push_back(av);
    }
    return static_cast<unsigned>(counted.size());
}
float targetState(Query& q){
    Section section(q.r.out.diagnostics,"target state");auto& d=q.r.out.diagnostics;
    auto failed=[&](const Failure& f,const char* fallback){if(fatal(f))throw f;if(!d.targetFailure)d.targetFailure=f.detail?f.detail:fallback;};
    constexpr std::array<A,6> slots{Rva::r63764d3978ea,Rva::r925e0d02cbe3,Rva::r4051d1bff3b4,Rva::r482b567640b6,Rva::r4b4d6433383e,Rva::r7b38f5588e62};
    for(unsigned i=0;i<6;++i){try{const A av=q.r.get<A>(q.base+slots[i]);d.stateAvs[i]=av?q.av(q.source,av):0;if(d.stateAvs[i]==0)d.stateContributions[i]=0;}catch(const Failure& f){failed(f,"target-bonus source AV");}}
    const bool effectsNeeded=std::any_of(d.stateAvs.begin(),d.stateAvs.begin()+4,[](float v){return std::isfinite(v)&&v!=0;});
    if(effectsNeeded){try{const auto effects=activeEffects(q);for(unsigned i=0;i<4;++i)if(std::isfinite(d.stateAvs[i])&&d.stateAvs[i]!=0){try{d.stateContributions[i]=status(q,i,effects)?d.stateAvs[i]*0.01f:0;}catch(const Failure& f){failed(f,"active-effect status field");}}}catch(const Failure& f){failed(f,"active-effect list");}}
    if((std::isfinite(d.stateAvs[4])&&d.stateAvs[4]!=0)||(std::isfinite(d.stateAvs[5])&&d.stateAvs[5]>0)){
        try{const A bptd=body(q);if(!crippled(q,bptd)){d.stateContributions[4]=d.stateContributions[5]=0;d.crippledParts=0;}
            else{if(std::isfinite(d.stateAvs[4]))d.stateContributions[4]=d.stateAvs[4]*0.01f;
                if(d.stateAvs[5]>0){d.crippledParts=crippledCount(q,bptd);d.stateContributions[5]=(static_cast<float>(d.crippledParts)*d.stateAvs[5])*0.01f;}
            }
        }catch(const Failure& f){failed(f,"body/limb AV data");}
    }
    if(std::isfinite(d.stateAvs[5])&&d.stateAvs[5]<=0)d.stateContributions[5]=0;
    float sum=0;for(unsigned i:{4u,5u,0u,1u,2u,3u}){const float v=d.stateContributions[i];need(std::isfinite(v),Code::TargetState,"target predicate/AV unavailable");sum+=v;}return sum;
}
unsigned selectedPart(Query& q,const EstimateContext& c,A* selected=nullptr){
    auto& r=q.r;const A v=c.vats;need(ptr(v)&&r.get<A>(v)==q.base+Rva::r2b5403668714,Code::Part);
    const auto selection=r.block<HudLayout::hd24ff3db387b>(v+HudLayout::hf688c938f13b);need(at<unsigned>(selection.data(),0)==c.selectionIndex,Code::Part);
    const unsigned index=at<unsigned>(selection.data(),4),count=r.get<unsigned>(v+HudLayout::h2fa722c4f068);
    need(count<=26&&index<count&&c.selectionIndex<r.get<unsigned>(v+0x168),Code::Part);
    const A indices=r.get<A>(v+0x158),targets=r.get<A>(v+0x140);need(ptr(indices)&&ptr(targets),Code::Part);
    const unsigned slot=r.get<unsigned>(indices+c.selectionIndex*8ULL);need(slot==c.selectionSlot&&slot<4096&&r.get<A>(targets+slot*8ULL)==q.target,Code::Part);

    const A container=v+0x250;const auto h=r.block<8>(container);const unsigned relative=at<unsigned short>(h.data(),6);need(relative>=8&&relative<=4096,Code::Part);
    A rows=container+relative;if(at<int>(h.data(),0)>=0)rows=r.get<A>(rows);need(ptr(rows),Code::Part);
    const A part=r.get<A>(rows+index*static_cast<A>(HudLayout::h02b31b2e0edd));need(ptr(part),Code::Part);
    const A bptd=body(q);need(bptd!=0,Code::Part);const auto parts=r.block<26*8>(bptd+0x78);bool member=false;
    for(unsigned i=0;i<26;++i)member=member||at<A>(parts.data(),i*8)==part;
    need(member,Code::Part);const unsigned canonical=r.get<unsigned char>(part+0x139);

    need(canonical<26&&at<A>(parts.data(),canonical*8)==part,Code::Part);if(selected)*selected=part;return canonical;
}
AttackBreakdown breakdown(const CombatMath::AttackPrefix& prefix,const CombatMath::AttackSuffix& suffix,
                          const CombatMath::AttackResult& result,int discriminator) noexcept {
    AttackBreakdown out{};out.weaponDiscriminator=discriminator;
    out.additiveSeed=prefix.seed.additive;out.multiplicativeSeed=prefix.seed.multiplicative;
    if(std::isfinite(prefix.firingFactor))out.firingBonus=prefix.firingFactor-1.0f;
    out.apBonus=prefix.apBonus;out.powerBonus=prefix.powerBonus;
    out.proximityBonus=prefix.proximityBonus;out.receivedBonus=prefix.receivedBonus;
    out.stateBonus=prefix.stateBonus;out.partBonus=prefix.partBonus;
    out.consecutiveBonus=prefix.consecutiveBonus;
    out.sourceScale=prefix.sourceScale;out.ep35=prefix.ep35;
    out.weaponIndexFactor=prefix.weaponIndexFactor;out.weaponEffectFactor=prefix.weaponEffectFactor;
    out.attackDamageMult=suffix.attackDamageMult;out.pvpFactor=suffix.pvpFactor;
    out.shotCountFactor=suffix.shotCountFactor;out.fsourceFactor=suffix.fsourceFactor;
    out.targetFactor=suffix.targetFactor;out.sneakFactor=suffix.sneakFactor;
    out.criticalFactor=suffix.criticalFactor;out.contextFactor=suffix.contextFactor;
    if(result.ep167Seed)out.additiveBeforeEp167=result.ep167Seed.value;
    if(result.ep167Seed&&result.additive)
        out.ep167Contribution=result.additive.value-result.ep167Seed.value;
    return out;
}
}
}
}
