#pragma once

#include "diagnostics.h"

namespace MoreCombatInfo::Diagnostics {
inline void publishSnapshot(const Distance::Snapshot& snapshot,const PollStats& stats) noexcept {
    writeSnapshot(snapshot,stats);
}
}
