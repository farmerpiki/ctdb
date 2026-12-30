#pragma once
#include <compare>
#include <string_view>

namespace ctdb {
// Length-delimited binary bytes. Embedded zeroes and invalid UTF-8 are data.
// The distinct type carries PostgreSQL BYTEA semantics through reflected rows.
struct bytea_view {
    std::string_view bytes{};
    constexpr bytea_view()=default;
    constexpr bytea_view(std::string_view value):bytes(value){}
    constexpr std::string_view raw() const noexcept {return bytes;}
    constexpr operator std::string_view() const noexcept {return bytes;}
    constexpr std::size_t size() const noexcept {return bytes.size();}
    constexpr bool empty() const noexcept {return bytes.empty();}
    constexpr auto operator<=>(bytea_view const&) const=default;
};
namespace detail {
constexpr std::string_view raw_text(bytea_view value) noexcept {return value.raw();}
}
}
