#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "../distance/process_reader.h"
#include "../charge_time/attack_prediction.h"
#include "../combat_snapshot/snapshot_builder.h"
#include "../runtime/sync.h"
#include "poll_stats.h"
#include <mutex>

namespace MoreCombatInfo {
inline std::uint64_t qpcMicroseconds(LONGLONG ticks) noexcept {
    static const LONGLONG frequency=[](){LARGE_INTEGER value{};QueryPerformanceFrequency(&value);return value.QuadPart;}();
    return frequency>0?static_cast<std::uint64_t>(ticks)*1000000ull/static_cast<std::uint64_t>(frequency):0;
}
inline bool sameSelection(const Distance::Snapshot& a,const Distance::Snapshot& b) noexcept {
    const auto& x=a.locked;const auto& y=b.locked;
    return a.playerAddress==b.playerAddress&&y.identityValid&&x.target==y.target&&
        x.formId==y.formId&&x.object==y.object&&x.menu==y.menu&&
        x.selectionIndex==y.selectionIndex&&x.selectionSlot==y.selectionSlot;
}

inline Distance::Snapshot collect(const ReadOnly::Reader& source,ReadOnly::Address base,bool trace=false) {
    LabCombat::CountedReader r(source);
    Distance::Settings settings{};
    settings.vats=true;
    settings.attack=true;
    auto out=Distance::sample(r,base,settings);
    const auto& target=out.locked;
    const auto actor=target.identityValid&&target.actorTarget?target.target:0;
    LabCombat::collectAttackPasses(r,base,out,true,trace);
    if(!actor)out.retention.status=DamageRetention::Status::NoTarget;
    const auto identityStart=r.calls,identityBytes=r.bytes;
    settings.vats=false;
    const auto after=Distance::sample(r,base,settings);
    out.readCalls+=r.calls-identityStart;out.readBytes+=r.bytes-identityBytes;
    if(actor&&!sameSelection(out,after)){
        using C=AttackPrediction::Code;
        const AttackPrediction::Value changed{CombatMath::unknown,C::Changed};
        out.attack.additive=out.attack.multiplicative=changed;
        out.attack.estimate.additive=out.attack.estimate.multiplicative=changed;
        out.attack.breakdown={};out.attack.estimate.breakdown={};
        out.attack.estimate.knownPrefix=out.attack.estimate.knownEpAddition=CombatMath::unknown;
        out.attack.weakpoint.multiplier=changed;
        out.attack.weakpoint.raw=out.attack.weakpoint.afterEp204=out.attack.weakpoint.afterEp196=CombatMath::unknown;
        AttackPrediction::invalidate(out.attack.incoming,C::Changed);
        AttackPrediction::invalidateDamage(out.attack,C::Changed);
        out.retention.status=DamageRetention::Status::Changed;out.retention.value=CombatMath::unknown;
        out.vats=Distance::Status::Changed;out.locked.identityValid=false;
    }else{
        const bool ready=out.retention.status==DamageRetention::Status::Ready&&
            AttackPrediction::rangeIdentityReady(out.retention,out.attack.incoming);
        const auto code=out.retention.status==DamageRetention::Status::Changed||
            (out.retention.status==DamageRetention::Status::Ready&&!ready)?
            AttackPrediction::Code::Changed:AttackPrediction::Code::Range;
        AttackPrediction::finalizeDamage(out.attack,out.retention.value,out.retention.projectiles,
            ready,ready?AttackPrediction::Code::Ready:code);
    }
    out.attack.playerId=out.playerFormId;
    return out;
}

class Sampler final {
public:
    void stopAsync() noexcept {
        if(stop_)return;
        stop_=true;
        Distance::Snapshot stopped{};stopped.vats=Distance::Status::Stopped;
        stopped.retention.status=DamageRetention::Status::Stopped;stopped.sampledAt=GetTickCount64();
        std::lock_guard<LabSync::Mutex> lock(mutex_);value_=stopped;
    }
    bool unsupported() const noexcept { return unsupported_; }
    void setTraceUi(bool value) noexcept { traceUi_=value; }

    bool poll(ULONGLONG now,Distance::Snapshot& published) noexcept {
        if(stop_)return false;
        if(now<nextPoll_)return false;
        nextPoll_=now+SampleIntervalMs;
        LARGE_INTEGER pollStart{},pollEnd{};
        QueryPerformanceCounter(&pollStart);
        std::uint64_t connectUs=0;
        Distance::Snapshot next{};
        try{
            if(!reader_.alive()&&!unsupported_&&now>=retry_){
                LARGE_INTEGER connectStart{},connectEnd{};
                QueryPerformanceCounter(&connectStart);
                reader_.connect(GetCurrentProcessId());
                QueryPerformanceCounter(&connectEnd);

                connectUs=qpcMicroseconds(connectEnd.QuadPart-connectStart.QuadPart);
                stats_.connectUs=connectUs;
                unsupported_=reader_.error()==ERROR_REVISION_MISMATCH||reader_.error()==ERROR_BAD_EXE_FORMAT;
                if(unsupported_)stop_=true;
                retry_=GetTickCount64()+2000;
            }
            if(reader_.alive()){
                next=collect(reader_,reader_.base(),traceUi_);next.attack.image.verified=true;
            }else{
                const auto code=unsupported_?AttackPrediction::Code::Version:AttackPrediction::Code::Read;
                next.vats=unsupported_?Distance::Status::UnsupportedImage:Distance::Status::ReadFailed;
                next.retention.status=DamageRetention::Status::ReadFailed;
                next.attack.additive.code=next.attack.multiplicative.code=code;
                next.attack.estimate.additive.code=next.attack.estimate.multiplicative.code=code;
                next.attack.weakpoint.multiplier.code=code;
                AttackPrediction::invalidate(next.attack.incoming,code);
                AttackPrediction::invalidateDamage(next.attack,code);
                next.error=reader_.error();next.attack.image.error=reader_.error();
            }
        }catch(...){
            next={};next.error=ERROR_NOT_ENOUGH_MEMORY;next.vats=Distance::Status::ReadFailed;
            AttackPrediction::invalidate(next.attack.incoming,AttackPrediction::Code::Read);
            AttackPrediction::invalidateDamage(next.attack,AttackPrediction::Code::Read);
        }
        const auto finished=GetTickCount64();
        next.attack.image.module=reader_.base();next.attack.image.imageSize=Distance::imageSize;
        next.attack.sampleStartedAt=now;next.attack.sampledAt=finished;next.sampledAt=finished;
        next.attack.sampleDurationMs=static_cast<unsigned>(finished-now);

        {std::lock_guard<LabSync::Mutex> lock(mutex_);value_=next;}
        QueryPerformanceCounter(&pollEnd);
        const auto totalUs=qpcMicroseconds(pollEnd.QuadPart-pollStart.QuadPart);
        const auto workUs=totalUs>connectUs?totalUs-connectUs:0;
        const auto& locked=next.locked;
        stats_.add(locked.identityValid&&locked.actorTarget&&locked.target!=0,workUs);
        published=next;
        return true;
    }
    bool latest(Distance::Snapshot& out) noexcept {
        std::unique_lock<LabSync::Mutex> lock(mutex_,std::try_to_lock);
        if(!lock.owns_lock())return false;out=value_;return true;
    }
    const PollStats& stats() const noexcept {return stats_;}
    static constexpr ULONGLONG SampleIntervalMs=100;
private:
    LabSync::Mutex mutex_;
    Distance::Snapshot value_{};
    Distance::ProcessReader reader_;
    PollStats stats_{};
    bool traceUi_=false;
    bool stop_=false,unsupported_=false;
    ULONGLONG nextPoll_=0,retry_=0;
};
}
