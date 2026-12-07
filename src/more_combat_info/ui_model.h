#pragma once
#include "strings.h"
#include "../distance/distance.h"
#include <cstdint>
#include <string>
#include <vector>

namespace MoreCombatInfo {
enum class DisplayMode { Simple, Detailed, Diagnostic };
constexpr std::uint64_t liveSampleAgeLimitMs=2000;

struct Field {
    std::string label;
    std::string value;
    std::string badge;
    std::string errorCode;
    bool muted=false;
};

struct Group {
    std::string id;
    std::string title;
    std::vector<Field> fields;
};

DisplayMode parseDisplayMode(const std::string& text) noexcept;
const char* displayModeName(DisplayMode mode) noexcept;
std::size_t visibleGroupCount(DisplayMode mode) noexcept;
bool sampleIsLive(const Distance::Snapshot& snapshot,std::uint64_t now) noexcept;
std::vector<Group> buildViewModel(const Distance::Snapshot& snapshot,const TextCatalog& text,
                                  DisplayMode mode,std::uint64_t now);
}
