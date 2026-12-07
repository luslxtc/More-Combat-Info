#include "perk_range.h"
#include <cmath>

namespace CombatMath {
Scalar foldEp141(const RangeEffect* effects,std::size_t count,bool complete) noexcept {
    return foldEntryPoint(1,effects,count,complete);
}
Scalar foldEntryPoint(float seed,const RangeEffect* effects,std::size_t count,bool complete) noexcept {
    if(!complete)return {Error::IncompleteEffectList};
    if(!std::isfinite(seed)||(count&&!effects)||count>4096)return {};
    float value=seed;
    for(std::size_t i=0;i<count;++i){const auto& effect=effects[i];
        if(effect.condition==Condition::Rejected)continue;
        if(effect.condition!=Condition::Matched)return {Error::UnknownCondition};
        const bool avOperation=effect.operation==EntryOperation::AddActorValue||effect.operation==EntryOperation::MultiplyOnePlusActorValue;
        if(avOperation&&!effect.actorValuePresent)continue;
        if(!std::isfinite(effect.evaluatedValue))return {};
        if(avOperation&&!std::isfinite(effect.actorValue))return {};
        switch(effect.operation){
        case EntryOperation::Set:value=effect.evaluatedValue;break;
        case EntryOperation::Add:value=effect.evaluatedValue+value;break;
        case EntryOperation::Multiply:value=effect.evaluatedValue*value;break;
        case EntryOperation::AddActorValue:{const float v=effect.actorValue*effect.evaluatedValue;value=v+value;break;}
        case EntryOperation::AbsoluteValue:value=std::fabs(value);break;
        case EntryOperation::NegativeAbsoluteValue:value=-std::fabs(value);break;
        case EntryOperation::MultiplyOnePlusActorValue:{float v=effect.actorValue*effect.evaluatedValue;v+=1;value=v*value;break;}
        default:return {Error::UnsupportedOperation};
        }
        if(!std::isfinite(value))return {Error::NonfiniteResult};
    }
    return {Error::None,value};
}
}
