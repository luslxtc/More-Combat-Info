#pragma once
#include "damage_prediction.h"
#include <cmath>
#include <initializer_list>

namespace CombatMath {
enum class Truth : signed char { Unknown=-1, Rejected=0, Accepted=1 };
inline Truth conjunction(Truth a,Truth b) noexcept {
    if(a==Truth::Rejected||b==Truth::Rejected)return Truth::Rejected;
    return a==Truth::Accepted&&b==Truth::Accepted?Truth::Accepted:Truth::Unknown;
}
inline Truth disjunction(Truth a,Truth b) noexcept {
    if(a==Truth::Accepted||b==Truth::Accepted)return Truth::Accepted;
    return a==Truth::Rejected&&b==Truth::Rejected?Truth::Rejected:Truth::Unknown;
}

inline Truth compareCondition(float value,float comparison,unsigned operation,bool contextResolved=true) noexcept {
    if(!contextResolved||!std::isfinite(value)||!std::isfinite(comparison)||operation>5)return Truth::Unknown;
    bool v=false;
    switch(operation){case 0:v=value==comparison;break;case 1:v=value!=comparison;break;
    case 2:v=value>comparison;break;case 3:v=value>=comparison;break;
    case 4:v=value<comparison;break;case 5:v=value<=comparison;break;}
    return v?Truth::Accepted:Truth::Rejected;
}
struct ConditionTerm {Truth value=Truth::Unknown;bool orNext=false;};

inline Truth conditionPage(const ConditionTerm* terms,std::size_t count,bool complete) noexcept {
    if(!complete||(count&&!terms)||count>512)return Truth::Unknown;
    Truth total=Truth::Accepted,run=Truth::Rejected;
    for(std::size_t i=0;i<count;++i){run=disjunction(run,terms[i].value);
        if(!terms[i].orNext||i+1==count){total=conjunction(total,run);run=Truth::Rejected;}}
    return total;
}

inline bool identityEffect(const RangeEffect& e) noexcept {
    if(!std::isfinite(e.evaluatedValue))return false;
    switch(e.operation){case EntryOperation::Add:return e.evaluatedValue==0;
    case EntryOperation::Multiply:return e.evaluatedValue==1;
    case EntryOperation::AddActorValue:case EntryOperation::MultiplyOnePlusActorValue:
        return !e.actorValuePresent||(std::isfinite(e.actorValue)&&e.actorValue==0);
    default:return false;}
}
inline Scalar predictEntryPoint(float seed,const RangeEffect* effects,std::size_t count,bool complete) noexcept {
    if(!complete)return {Error::IncompleteEffectList};
    if(!std::isfinite(seed)||(count&&!effects)||count>4096)return {};
    float value=seed;
    for(std::size_t i=0;i<count;++i){auto e=effects[i];
        if(e.condition==Condition::Unknown&&identityEffect(e))continue;
        const auto next=foldEntryPoint(value,&e,1,true);if(!next)return next;value=next.value;}
    return {Error::None,value};
}

struct ResistanceComponents {float primary=unknown,secondary=unknown,effects=unknown,equipment=unknown,sourceScale=unknown;};
inline Scalar effectiveResistance(ResistanceComponents c) noexcept {
    for(float v:{c.primary,c.secondary,c.effects,c.equipment,c.sourceScale})if(!std::isfinite(v))return {};
    float value=c.primary+c.secondary;value=c.effects+value;value=c.equipment+value;value*=c.sourceScale;
    return std::isfinite(value)?Scalar{Error::None,value}:Scalar{Error::NonfiniteResult};
}
}
