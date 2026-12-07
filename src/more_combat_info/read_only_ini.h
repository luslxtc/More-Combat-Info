#pragma once
#include "configuration.h"
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

namespace MoreCombatInfo::Configuration {
struct ReadOnlyOptions {
    Options display{"Simple", L"diagnostics"};
    unsigned position = 0;
    std::uint64_t page = 1;
    float offsetX = 0;
    float offsetY = 0;
};

class ReadOnlyIni {
public:
    ReadOnlyIni() = default;
    explicit ReadOnlyIni(std::wstring path) : path_(std::move(path)) {}

    const ReadOnlyOptions& poll(std::uint64_t nowMs) {
        if (lastPoll_ && nowMs - *lastPoll_ < 1000)
            return options_;
        lastPoll_ = nowMs;

        const auto before = stamp();
        if (!before || (loaded_ && before->matches(*loaded_)))
            return options_;
        ReadOnlyOptions candidate;
        if (!readOptions(candidate))
            return options_;
        const auto after = stamp();
        if (after && before->matches(*after)) {
            options_ = std::move(candidate);
            loaded_ = after;
        }
        return options_;
    }

private:
    struct FileStamp {
        BY_HANDLE_FILE_INFORMATION info{};

        bool matches(const FileStamp& other) const noexcept {
            return info.dwVolumeSerialNumber == other.info.dwVolumeSerialNumber &&
                info.nFileIndexHigh == other.info.nFileIndexHigh &&
                info.nFileIndexLow == other.info.nFileIndexLow &&
                info.nFileSizeHigh == other.info.nFileSizeHigh &&
                info.nFileSizeLow == other.info.nFileSizeLow &&
                CompareFileTime(&info.ftLastWriteTime, &other.info.ftLastWriteTime) == 0;
        }
    };

    std::optional<FileStamp> stamp() const noexcept {
        const HANDLE file = CreateFileW(path_.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return std::nullopt;
        FileStamp result;
        const bool read = GetFileInformationByHandle(file, &result.info) != FALSE;
        CloseHandle(file);
        if (!read)
            return std::nullopt;
        return result;
    }

    static float parseOffset(std::string_view text) noexcept {
        text = detail::trim(text);
        if (text.empty())
            return 0.0f;
        if (text.size() >= 2 && text.front() == '+' && text[1] != '-' && text[1] != '+')
            text.remove_prefix(1);
        float value = 0.0f;
        const auto res = std::from_chars(text.data(), text.data() + text.size(), value);
        if (res.ec != std::errc() || res.ptr != text.data() + text.size() || !std::isfinite(value))
            return 0.0f;
        return value;
    }

    bool readOptions(ReadOnlyOptions& result) const {
        std::string content;
        if (!detail::readIniBytes(path_, content))
            return false;
        detail::forEachEntry(content, [&](std::string_view section, std::string_view key, std::string_view val) {
            detail::applyOptionEntry(result.display, section, key, val);
            if (!detail::iequals(section, "HUD"))
                return;
            if (detail::iequals(key, "Position")) {

                if (val == "0" || val == "1" || val == "2")
                    result.position = static_cast<unsigned>(val.front() - '0');
                else
                    result.position = 0;
            } else if (detail::iequals(key, "Page")) {
                result.page = 1;
                if (!val.empty() && val.find_first_not_of("0123456789") == std::string_view::npos) {
                    std::uint64_t requested = 0;
                    const auto res = std::from_chars(val.data(), val.data() + val.size(), requested, 10);
                    if (res.ec == std::errc() && requested > 0)
                        result.page = requested;
                    else if (res.ec == std::errc::result_out_of_range && res.ptr == val.data() + val.size())
                        result.page = (std::numeric_limits<std::uint64_t>::max)();
                }
            } else if (detail::iequals(key, "OffsetX")) {
                result.offsetX = parseOffset(val);
            } else if (detail::iequals(key, "OffsetY")) {
                result.offsetY = parseOffset(val);
            }
        });
        return true;
    }

    std::wstring path_;
    ReadOnlyOptions options_;
    std::optional<std::uint64_t> lastPoll_;
    std::optional<FileStamp> loaded_;
};
}
