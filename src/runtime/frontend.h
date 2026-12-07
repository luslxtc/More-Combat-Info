#pragma once
#include <cstddef>
#include <string>

namespace LabUi { struct State; }
namespace LabRuntime::Frontend {

const wchar_t* executableName() noexcept;
const wchar_t* settingsFileName() noexcept;
bool configure(const std::wstring& ini,LabUi::State& state);
void beforeFrame(LabUi::State& state,bool testing);
void stop() noexcept;
void trace(const char* line,std::size_t size) noexcept;
}
