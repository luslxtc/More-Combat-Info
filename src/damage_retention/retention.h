#pragma once
#include "../runtime/read_only_memory.h"
#include "../combat_math/range_damage.h"
#include <array>

namespace DamageRetention {
using Address=ReadOnly::Address;
enum class Status { Disabled, NoTarget, UnsupportedTarget, Ready, WeaponUnavailable, ScaleUnavailable, PerkUnavailable, CurveUnavailable, ReadFailed, Changed, Stopped };
const char* reason(Status) noexcept;
struct Target {
    Address player=0,object=0;
    std::uint32_t formId=0;
    bool actor=false;
    std::array<float,3> playerPosition{},position{};
};
struct Snapshot {
    Status status=Status::Disabled;
    Address instance=0,item=0,firingData=0;
    std::uint32_t weaponId=0,targetId=0,projectiles=0,candidates=0,readCalls=0,readBytes=0,error=0;
    float distance=CombatMath::unknown,playerScale=CombatMath::unknown,targetScale=CombatMath::unknown;
    float min=CombatMath::unknown,max=CombatMath::unknown,outside=CombatMath::unknown,multiplier=CombatMath::unknown;
    float effectiveMin=CombatMath::unknown,effectiveMax=CombatMath::unknown,value=CombatMath::unknown;
    bool curveEnabled=false,projectileConditionPredicted=false;
};
struct Equipped {
    Status status=Status::WeaponUnavailable;
    Address weapon=0,instance=0,item=0;
    std::uint32_t id=0;
};

Equipped equipped(const ReadOnly::Reader&,Address module,Address player) noexcept;

Snapshot sample(const ReadOnly::Reader&,Address module,const Target&) noexcept;
}
