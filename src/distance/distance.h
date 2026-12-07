#pragma once
#include "../runtime/read_only_memory.h"
#include "../damage_retention/retention.h"
#include "../combat_math/attack_snapshot.h"
#include <array>
#include "platform_layout.h"

namespace Distance {
using Address=ReadOnly::Address;
constexpr std::uint32_t imageSize=HudLayout::imageSize;
enum class Status { Disabled, Ready, NoWorld, NoTarget, ReadFailed, Changed, InvalidLayout, ScaleUnavailable, UnsupportedImage, Starting, Stopped };
const char* reason(Status) noexcept;
struct Vats {
    std::uint32_t formId=0;
    Address object=0,target=0,player=0;
    bool alternate=false,actorTarget=false,identityValid=false;
    std::uint32_t selectionIndex=0,selectionSlot=0;
    Address targetList=0,indexList=0,menu=0,ui=0;
    float rawDistance=0,effectiveDistance=0,playerScale=0,targetScale=0;
    std::array<float,3> playerPosition{},targetPosition{};
};
struct Snapshot {
    Status vats=Status::Starting;
    Vats locked{};
    DamageRetention::Snapshot retention{};
    AttackPrediction::Snapshot attack{};
    Address playerAddress=0;
    std::uint32_t playerFormId=0;
    std::uint64_t sampledAt=0;
    std::uint32_t readCalls=0,readBytes=0,error=0;
};
struct Settings {
    bool vats=true,retention=false,attack=false;
};

Snapshot sample(const ReadOnly::Reader&,Address module,Settings) noexcept;
bool effective(float raw,bool alternate,float playerScale,float targetScale,bool actorTarget,float& out) noexcept;
}
