#pragma once
#include <array>
#include <cstdint>

namespace MoreCombatInfo {

inline constexpr std::size_t PollBucketCount = 8;
inline constexpr std::uint64_t PollBucketEdgesUs[PollBucketCount - 1] =
    {100, 250, 500, 1000, 2000, 5000, 10000};

struct PollHistogram {
    std::array<std::uint64_t, PollBucketCount> buckets{};
    std::uint64_t count = 0;
    std::uint64_t maxUs = 0;

    void add(std::uint64_t us) noexcept {
        count++;
        if (us > maxUs) maxUs = us;
        std::size_t bucket = 0;
        while (bucket + 1 < PollBucketCount && us >= PollBucketEdgesUs[bucket])
            ++bucket;
        buckets[bucket]++;
    }
};

struct PollStats {
    PollHistogram withTarget{};
    PollHistogram withoutTarget{};

    std::uint64_t connectUs = 0;

    void add(bool target, std::uint64_t us) noexcept {
        (target ? withTarget : withoutTarget).add(us);
    }
};
}
