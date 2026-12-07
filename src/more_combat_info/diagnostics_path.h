#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>
#include <string>

namespace MoreCombatInfo {
inline std::wstring localDiagnosticsDirectory(const std::filesystem::path& gameDirectory,
                                              const std::wstring& localAppData) {
    if(!localAppData.empty())
        return (std::filesystem::path(localAppData)/L"MoreCombatInfo"/L"diagnostics").wstring();
    return (gameDirectory/L"diagnostics").wstring();
}
inline std::wstring environmentLocalAppData() {
    const DWORD needed=GetEnvironmentVariableW(L"LOCALAPPDATA",nullptr,0);
    if(needed<=1)return {};
    std::wstring value(needed,L'\0');
    const DWORD count=GetEnvironmentVariableW(L"LOCALAPPDATA",&value[0],needed);
    if(!count||count>=needed)return {};
    value.resize(count);
    return value;
}
inline bool isDefaultDiagnosticsSetting(const std::wstring& configured) {
    if(configured.empty())return false;
    const auto normalized=std::filesystem::path(configured).lexically_normal().wstring();
    return _wcsicmp(normalized.c_str(),L"diagnostics")==0;
}
inline std::wstring configuredDiagnosticsDirectory(const std::wstring& configured,
                                                   const std::filesystem::path& gameDirectory,
                                                   const std::wstring& localAppData) {
    if(configured.empty())return localDiagnosticsDirectory(gameDirectory,localAppData);
    std::filesystem::path path(configured);
    if(path.is_relative())path=gameDirectory/path;
    return path.wstring();
}
inline std::wstring fallbackDiagnosticsDirectory(const std::wstring& configured,
                                                 const std::filesystem::path& gameDirectory,
                                                 const std::wstring& localAppData) {
    if(!isDefaultDiagnosticsSetting(configured)||localAppData.empty())return {};
    const auto primary=std::filesystem::path(configuredDiagnosticsDirectory(configured,gameDirectory,localAppData)).lexically_normal();
    const auto fallback=(std::filesystem::path(localAppData)/L"MoreCombatInfo"/L"diagnostics").lexically_normal();
    if(_wcsicmp(primary.c_str(),fallback.c_str())==0)return {};
    return fallback.wstring();
}
}
