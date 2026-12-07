#pragma once
#include <string>
#include <unordered_map>

namespace MoreCombatInfo {
class TextCatalog final {
public:
    TextCatalog();
    bool load(const std::wstring& path,std::string& error) noexcept;
    const std::string& get(const std::string& key) const noexcept;
    bool contains(const std::string& key) const noexcept;
    std::size_t size() const noexcept { return values_.size(); }
    void clear() noexcept { values_.clear(); }

private:
    std::unordered_map<std::string,std::string> values_;
    static const std::string missing_;
};
}
