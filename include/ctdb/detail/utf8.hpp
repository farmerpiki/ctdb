#pragma once
#include <string_view>
#include <algorithm>
#include <cstddef>

namespace ctdb::detail {
constexpr char32_t ascii_fold(char32_t value) noexcept {
    return value>=U'A' && value<=U'Z' ? value+(U'a'-U'A') : value;
}
constexpr bool ascii_iequal(std::string_view a,std::string_view b) noexcept {
    return std::ranges::equal(a,b,{},ascii_fold,ascii_fold);
}
struct utf8_scalar { char32_t value{}; std::size_t next{}; bool valid{}; };
// PostgreSQL UTF8 text excludes NUL, surrogates, overlong sequences and > U+10FFFF.
constexpr utf8_scalar read_utf8(std::string_view text, std::size_t at) noexcept {
    if (at >= text.size()) return {};
    auto const first = static_cast<unsigned char>(text[at++]);
    if (first > 0 && first < 0x80) return {first, at, true};
    unsigned remaining{};
    char32_t value{}, minimum{};
    if (first >= 0xc2 && first <= 0xdf) { remaining=1; value=first & 0x1f; minimum=0x80; }
    else if (first >= 0xe0 && first <= 0xef) { remaining=2; value=first & 0x0f; minimum=0x800; }
    else if (first >= 0xf0 && first <= 0xf4) { remaining=3; value=first & 0x07; minimum=0x10000; }
    else return {};
    if (remaining > text.size()-at) return {};
    for (unsigned i=0; i<remaining; ++i) {
        auto const byte=static_cast<unsigned char>(text[at++]);
        if ((byte & 0xc0) != 0x80) return {};
        value=(value << 6) | (byte & 0x3f);
    }
    return {value,at,value >= minimum && value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff)};
}
constexpr bool valid_utf8(std::string_view text) noexcept {
    for (std::size_t at=0; at<text.size();) {
        auto const scalar=read_utf8(text,at);
        if (!scalar.valid) return false;
        at=scalar.next;
    }
    return true;
}
}
