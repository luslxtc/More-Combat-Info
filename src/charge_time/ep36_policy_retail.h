#pragma once

#include "ep36_policy.generated.h"

namespace AttackPrediction::Ep36Policy {
inline constexpr std::uint32_t retailHellcatPerk=0x0060DBBF;
inline constexpr std::uint32_t retailHellcatCurveInput=0x000003A3;
inline constexpr std::uint32_t worldPetOwnerLink=0x008ABEF5;

inline constexpr Record retailOverrides[] = {
    {0x0060DBBFu, 0, 0x00000000u, 0x0060DF47u, 0, 0, 3, Action::PotentialZeroGate},
    {0x006313DFu, 2, 0x3F400000u, 0, 0, 0, 3, Action::Retain},
    {0x008AA4E5u, 0, 0x3FC00000u, 0, 0, 0, 3, Action::Skip},
    {0x008AA4E8u, 1, 0x3D4CCCCDu, 0, 0, 0, 3, Action::Retain},
    {0x008AA4E8u, 5, 0x3DCCCCCDu, 0, 0, 0, 3, Action::Retain},
    {0x008AA4E8u, 10, 0x3E4CCCCDu, 0, 0, 0, 3, Action::Retain},
    {0x008AA4E8u, 15, 0x3E99999Au, 0, 0, 0, 3, Action::Retain},
    {0x008B3E49u, 0, 0x3FC00000u, 0, 0, 0, 3, Action::Retain},
    {0x008DC2CAu, 1, 0x3F4CCCCDu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CAu, 3, 0x3F2B851Fu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CAu, 5, 0x3F11EB85u, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CAu, 7, 0x3F000000u, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CCu, 1, 0x3F4CCCCDu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CCu, 3, 0x3F2B851Fu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CCu, 5, 0x3F11EB85u, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CCu, 7, 0x3F000000u, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CDu, 1, 0x3F4CCCCDu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CDu, 3, 0x3F2B851Fu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CDu, 5, 0x3F11EB85u, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CDu, 7, 0x3F000000u, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CEu, 1, 0x3F4CCCCDu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CEu, 3, 0x3F2B851Fu, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CEu, 5, 0x3F11EB85u, 0, 0, 0, 1, Action::Retain},
    {0x008DC2CEu, 7, 0x3F000000u, 0, 0, 0, 1, Action::Retain},
    {0x009281ADu, 0, 0x3E99999Au, 0, 0, 0, 3, Action::Retain},
    {0x009281AEu, 0, 0x3F19999Au, 0, 0, 0, 3, Action::Retain},
    {0x009281AFu, 0, 0x3F666666u, 0, 0, 0, 3, Action::Retain},
};

inline constexpr std::uint32_t retailRemoved[] = {0x00838A59u, 0x00838A5Cu};
}
