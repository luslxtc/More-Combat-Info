#pragma once
#include "range_damage.h"

namespace CombatMath {
enum class EntryOperation : unsigned {
    Unknown=0,Set=1,Add=2,Multiply=3,AddActorValue=5,AbsoluteValue=6,
    NegativeAbsoluteValue=7,MultiplyOnePlusActorValue=14
};
enum class Condition { Unknown, Rejected, Matched };
struct RangeEffect {
    EntryOperation operation=EntryOperation::Unknown;
    Condition condition=Condition::Unknown;

    float evaluatedValue=unknown;

    float actorValue=unknown;
    bool actorValuePresent=true;
};

Scalar foldEp141(const RangeEffect*,std::size_t count,bool completeOrderedList) noexcept;

Scalar foldEntryPoint(float seed,const RangeEffect*,std::size_t count,bool completeOrderedList) noexcept;
}
