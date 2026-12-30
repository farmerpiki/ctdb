#pragma once
#include <ctdb/ctdb.hpp>
#include <ctdb/detail/utf8.hpp>
#include <span>
#include <vector>

namespace ctdb::detail {
struct like_escape { bool enabled=true; char32_t value=92; };
constexpr std::expected<like_escape,error> parse_like_escape(std::string_view text) noexcept {
    if (text.empty()) return like_escape{false,0};
    auto const scalar=read_utf8(text,0);
    if (!scalar.valid) return std::unexpected(error::invalid_text_encoding);
    if (scalar.next!=text.size()) return std::unexpected(error::invalid_pattern);
    return like_escape{true,scalar.value};
}
constexpr status validate_pattern(std::string_view pattern, like_escape escape) noexcept {
    for (std::size_t at=0; at<pattern.size();) {
        auto const scalar=read_utf8(pattern,at);
        if (!scalar.valid) return std::unexpected(error::invalid_text_encoding);
        at=scalar.next;
        if (escape.enabled && scalar.value==escape.value) {
            if (at==pattern.size()) return std::unexpected(error::invalid_pattern);
            auto const quoted=read_utf8(pattern,at);
            if (!quoted.valid) return std::unexpected(error::invalid_text_encoding);
            at=quoted.next;
        }
    }
    return {};
}
enum class like_token_kind { literal, one, many };
struct like_token { like_token_kind kind{}; char32_t value{}; };
struct like_step { like_token token; std::size_t next; };
// Both cursors use indices. One advances UTF8 bytes, the other compiled tokens.
// Literal scalars are case-folded once when the cursor decodes/compiles them.
template<bool Insensitive> struct decoded_like_pattern {
    std::string_view source;
    like_escape escape;
    constexpr std::size_t size() const noexcept { return source.size(); }
    constexpr like_step read(std::size_t at) const noexcept {
        auto scalar=read_utf8(source,at);
        bool const quoted=escape.enabled && scalar.value==escape.value;
        if (quoted) scalar=read_utf8(source,scalar.next);
        if (!quoted && scalar.value==U'%') return {{like_token_kind::many,0},scalar.next};
        if (!quoted && scalar.value==U'_') return {{like_token_kind::one,0},scalar.next};
        return {{like_token_kind::literal,Insensitive ? ascii_fold(scalar.value) : scalar.value},scalar.next};
    }
};
struct compiled_like_pattern {
    std::span<like_token const> tokens;
    constexpr std::size_t size() const noexcept { return tokens.size(); }
    constexpr like_step read(std::size_t at) const noexcept { return {tokens[at],at+1}; }
};
template<bool Insensitive>
consteval auto compile_like_pattern(std::string_view pattern,like_escape escape={}) {
    if (!validate_pattern(pattern,escape)) throw "ctdb SQL: invalid LIKE pattern";
    std::vector<like_token> result;
    decoded_like_pattern<Insensitive> const source{pattern,escape};
    for (std::size_t at=0;at<source.size();) {
        auto const step=source.read(at);
        result.push_back(step.token);at=step.next;
    }
    return result;
}
// Inputs must have passed validation. Iterative wildcard backtracking uses O(1)
// per-call storage; worst-case work is O(subject characters * pattern tokens).
template<bool Insensitive,class Pattern>
constexpr bool match_like(std::string_view text,Pattern pattern) noexcept {
    std::size_t at{}, pat{}, retry_pattern=std::string_view::npos, retry_text{};
    while (at<text.size()) {
        if (pat<pattern.size()) {
            auto const step=pattern.read(pat);
            if (step.token.kind==like_token_kind::many) {
                retry_pattern=step.next; retry_text=at; pat=step.next;
                continue;
            }
            auto const value=read_utf8(text,at);
            auto const scalar=Insensitive ? ascii_fold(value.value) : value.value;
            if (step.token.kind==like_token_kind::one || scalar==step.token.value) {
                at=value.next; pat=step.next; continue;
            }
        }
        if (retry_pattern==std::string_view::npos) return false;
        retry_text=read_utf8(text,retry_text).next;
        at=retry_text; pat=retry_pattern;
    }
    while (pat<pattern.size()) {
        auto const step=pattern.read(pat);
        if (step.token.kind!=like_token_kind::many) return false;
        pat=step.next;
    }
    return true;
}
template<bool Insensitive>
constexpr bool like_match(std::string_view text,std::string_view pattern,like_escape escape={}) noexcept {
    return match_like<Insensitive>(text,decoded_like_pattern<Insensitive>{pattern,escape});
}
} // namespace ctdb::detail
