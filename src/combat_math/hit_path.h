#pragma once
#include "range_damage.h"
#include <cstdint>

namespace CombatMath {
struct Position {float x=unknown,y=unknown,z=unknown;};

Scalar referenceDistance(Position source,Position target) noexcept;

Scalar scaledHitDistance(float referenceDistance,float sourceScale,float targetScale,bool actorTarget) noexcept;

constexpr std::uint32_t actorHitFlags(std::uint32_t original,bool sixth,bool seventh,bool sourcePresent,std::uint32_t actorState) noexcept {
    auto flags=original|(1u<<18);
    flags=sixth?flags|(1u<<15):flags&~(1u<<15);
    flags=seventh?flags|(1u<<10):flags&~(1u<<10);
    if(sourcePresent&&(actorState&0x0E000000u)==0x0E000000u)flags|=1u<<12;
    return flags;
}
enum class HitRangePath { CallRangeFunction, SkipBit11, SkipBit15, AlternateBit12, MissingSource, MissingTarget };

constexpr HitRangePath hitRangePath(std::uint32_t flags,bool source=true,bool target=true) noexcept {
    if(flags&(1u<<12))return HitRangePath::AlternateBit12;
    if(flags&(1u<<11))return HitRangePath::SkipBit11;
    if(flags&(1u<<15))return HitRangePath::SkipBit15;
    if(!source)return HitRangePath::MissingSource;
    if(!target)return HitRangePath::MissingTarget;
    return HitRangePath::CallRangeFunction;
}
}
