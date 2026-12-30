#pragma once
#include <ctdb/detail/similar.hpp>

namespace ctdb::detail {
// Both SQL pattern syntaxes share one bounded parser, NFA and evaluator.
// Outer anchors select the search strategy; assertions inside alternatives
// and backreferences fail closed instead of using an allocating fallback.
constexpr std::expected<similar_program,error> compile_regular(std::string_view pattern) {
    bool const start=pattern.starts_with('^');if(start)pattern.remove_prefix(1);
    bool end=false;
    if(pattern.ends_with('$')) {
        std::size_t escapes{};for(auto i=pattern.size()-1;i && pattern[i-1]=='\\';--i)++escapes;
        if(escapes%2==0){end=true;pattern.remove_suffix(1);}
    }
    auto const language=start?(end?pattern_language::regular_full:pattern_language::regular_start):(end?pattern_language::regular_end:pattern_language::regular_search);
    return compile_similar(pattern,{},false,language);
}
consteval similar_program compile_regular_literal(std::string_view pattern) {
    auto const result=compile_regular(pattern);
    if(!result)throw "ctdb SQL: invalid, unsupported or excessive regular expression";
    return *result;
}
}
