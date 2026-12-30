#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace ctdb::sql {
template<std::size_t N> struct fixed_string {
    char data[N]{};
    consteval fixed_string(char const (&s)[N]) { for (std::size_t i = 0; i < N; ++i) data[i] = s[i]; }
    constexpr std::string_view view() const { return {data, N - 1}; }
};

namespace detail {
constexpr std::size_t max_columns = 64;
struct name {
    std::array<char, 64> bytes{};
    std::size_t size{};
    constexpr std::string_view view() const { return {bytes.data(), size}; }
    // Build an owned compile-time name without basic_string's pointer/null test.
    // GCC 16 + sanitizers can reject that test for a static descriptor subobject.
    constexpr std::string owned() const {
        std::string result;
        for (std::size_t i = 0; i < size; ++i) result += bytes[i];
        return result;
    }
    constexpr bool operator==(name const&) const = default;
};

constexpr name make_name(std::string_view text) {
    if (text.empty() || text.size() > 63) throw "ctdb SQL: identifiers must contain 1..63 ASCII bytes";
    name result;
    for (char c : text) {
        if (static_cast<unsigned char>(c) >= 128 || c == 0)
            throw "ctdb SQL: non-ASCII or NUL identifiers are unsupported";
        result.bytes[result.size++] = c;
    }
    return result;
}

} // namespace detail
} // namespace ctdb::sql
