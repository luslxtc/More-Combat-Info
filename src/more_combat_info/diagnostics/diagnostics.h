#pragma once
#include "../../distance/distance.h"
#include <string>
#include "../strings.h"
#include "../poll_stats.h"
#include "../../charge_time/attack_prediction.h"

namespace MoreCombatInfo::Diagnostics {
enum class State : unsigned { Disabled, Ready, Written, DirectoryFailed, OpenFailed, WriteFailed, Capacity, InternalError };
struct Status { State state=State::Disabled;unsigned error=0;std::uint64_t bytes=0,dropped=0,lastFailure=0,failures=0; };
bool configure(const std::wstring& directory,bool enabled,std::uint64_t capacity=64ull*1024*1024,
               const std::wstring& fallbackDirectory={},
               void (*onDirectoryChanged)(const std::wstring&)=nullptr) noexcept;
Status status() noexcept;
const char* stateName(State state) noexcept;
std::string warningText(const AttackPrediction::Snapshot& sample);
void trace(const char* text,std::size_t size) noexcept;
struct Guards {
    std::uint64_t kept=0,duplicates=0,changes=0,unknowns=0;
    bool failed=false,incomplete=false,verified=false;
};
inline Guards summarizeGuards(const AttackPrediction::Snapshot& attack) noexcept {
    Guards out;out.verified=attack.sampledAt!=0;
    const AttackPrediction::Diagnostics* passes[]={&attack.diagnostics,&attack.estimate.diagnostics,&attack.weakpoint.diagnostics,&attack.incoming.diagnostics};
    for(const auto* p:passes){
        out.kept+=p->uniqueGuards?p->uniqueGuards:p->guards;out.duplicates+=p->duplicateGuards;
        out.changes+=p->dataChanges;out.unknowns+=p->unknownCount;
        out.failed=out.failed||p->guardFailureStage||p->dataChanges;
        out.incomplete=out.incomplete||p->failureSection||p->avFailure||p->targetFailure;
        out.verified=out.verified&&p->verificationReads!=0;
    }
    const AttackPrediction::Code codes[]={attack.additive.code,attack.multiplicative.code,attack.estimate.additive.code,attack.estimate.multiplicative.code,attack.weakpoint.multiplier.code,attack.incoming.multiplier.code};
    for(const auto c:codes)if(c==AttackPrediction::Code::Changed)out.failed=true;
    out.verified=out.verified&&!out.failed&&!out.incomplete;return out;
}
#ifdef MORE_DIAGNOSTICS_TEST
void testFailWrite(bool partial) noexcept;
void testFailAccessDenied(bool failFallbackToo) noexcept;
void testHoldLock(void* ready,void* release) noexcept;
std::wstring configuredDirectoryForTest() noexcept;
#endif
void writeSnapshot(const Distance::Snapshot& snapshot,const PollStats& stats=PollStats{}) noexcept;
}
