#include "snapshot_builder.h"
#include "../charge_time/attack_prediction.h"
#include "../damage_retention/retention.h"

namespace LabCombat {
namespace {
template<class F,class R>
void measure(CountedReader& reader,R& result,F&& function){
    const auto calls=reader.calls,bytes=reader.bytes;
    result=function();
    result.reads=reader.calls-calls;result.bytes=reader.bytes-bytes;
}
}

void collectAttackPasses(const ReadOnly::Reader& source,ReadOnly::Address base,
                         Distance::Snapshot& out,bool countReads,bool trace){
    CountedReader counter(source);
    const ReadOnly::Reader& reader=countReads?static_cast<const ReadOnly::Reader&>(counter):source;
    const auto& target=out.locked;
    const auto actor=target.identityValid&&target.actorTarget?target.target:0;
    AttackPrediction::EstimateContext context{};
    context.trace=trace;
    context.vats=target.identityValid?target.object:0;
    context.selectionIndex=target.selectionIndex;context.selectionSlot=target.selectionSlot;
    if(countReads){
        measure(counter,out.attack,[&]{return AttackPrediction::sample(reader,base,out.playerAddress,actor,target.formId);});
        measure(counter,out.attack.estimate,[&]{return AttackPrediction::estimate(reader,base,out.playerAddress,actor,target.formId,context);});
        measure(counter,out.attack.weakpoint,[&]{return AttackPrediction::weakpoint(reader,base,out.playerAddress,actor,target.formId,context);});
        measure(counter,out.attack.incoming,[&]{return AttackPrediction::incoming(reader,base,out.playerAddress,actor,target.formId,context);});
    }else{
        out.attack=AttackPrediction::sample(reader,base,out.playerAddress,actor,target.formId);
        out.attack.estimate=AttackPrediction::estimate(reader,base,out.playerAddress,actor,target.formId,context);
        out.attack.weakpoint=AttackPrediction::weakpoint(reader,base,out.playerAddress,actor,target.formId,context);
        out.attack.incoming=AttackPrediction::incoming(reader,base,out.playerAddress,actor,target.formId,context);
    }
    const auto rangeStart=counter.calls,rangeBytes=counter.bytes;
    if(actor)out.retention=DamageRetention::sample(reader,base,
        {out.playerAddress,actor,target.formId,true,target.playerPosition,target.targetPosition});
    if(countReads){out.retention.readCalls=counter.calls-rangeStart;out.retention.readBytes=counter.bytes-rangeBytes;}
}
}
