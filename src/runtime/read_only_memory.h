#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace ReadOnly {
using Address = std::uint64_t;
constexpr Address userMax = 0x00007FFFFFFFFFFFULL;
inline bool range(Address at, std::size_t size) noexcept {
    return at >= 0x10000 && at <= userMax && size && size - 1 <= userMax - at;
}
inline bool add(Address base, std::uint64_t offset, std::size_t bytes, Address& out) noexcept {
    if (base > userMax || offset > userMax - base || !range(base + offset, bytes)) return false;
    out = base + offset; return true;
}
struct Result { std::size_t bytes = 0; std::uint32_t error = 0; };

struct Reader {
    virtual ~Reader() = default;
    virtual Result read(Address at, void* buffer, std::size_t bytes) const noexcept = 0;
};
template<class T> bool exact(const Reader& reader, Address at, T& out, Result& detail) noexcept {
    static_assert(std::is_trivially_copyable_v<T>);
    T value{};
    if (!range(at, sizeof(T))) { detail = {0, 487}; return false; }
    detail = reader.read(at, &value, sizeof(value));
    if (detail.error || detail.bytes != sizeof(T)) return false;
    out = value; return true;
}
}
