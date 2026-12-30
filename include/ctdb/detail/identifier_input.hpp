#pragma once
#include <ctdb/array_value.hpp>
#include <ctdb/detail/string_ops.hpp>
#include <ctdb/detail/utf8.hpp>

namespace ctdb::detail {
constexpr bool identifier_start(unsigned char c) noexcept {
    return (c>='A' && c<='Z') || (c>='a' && c<='z') || c=='_' || c>=128;
}
constexpr bool identifier_continue(unsigned char c) noexcept {
    return identifier_start(c) || (c>='0' && c<='9') || c=='$';
}
// PARSE_IDENT deliberately retains long identifiers. NAME casts impose the
// separate 63-byte limit. The returned offsets survive copies and WAL staging.
template<class Array>constexpr std::expected<Array,error> parse_identifier(std::string_view input,bool strict=true) {
    if(!valid_utf8(input))return std::unexpected(error::invalid_text_encoding);
    auto space=[](char c){return c==' ' || c=='\t' || c=='\n' || c=='\r' || c=='\f' || c=='\v';};
    auto trim=[&]{while(!input.empty() && space(input.front()))input.remove_prefix(1);};
    Array result;trim();
    for(;;) {
        text_builder<Array::text_bytes> word;
        if(input.starts_with('"')) {
            input.remove_prefix(1);bool closed=false;
            while(!input.empty()) {
                char c=input.front();input.remove_prefix(1);
                if(c=='"') {
                    if(!input.starts_with('"')){closed=true;break;}
                    input.remove_prefix(1);
                }
                if(!word.append(std::string_view(&c,1)))return std::unexpected(error::text_too_long);
            }
            if(!closed || word.value.size()==0)return std::unexpected(error::invalid_parameter);
        } else {
            if(input.empty() || !identifier_start(static_cast<unsigned char>(input.front())))return std::unexpected(error::invalid_parameter);
            auto const end=std::ranges::find_if_not(input,[](unsigned char c){return identifier_continue(c);});
            auto const size=static_cast<std::size_t>(end-input.begin());
            if(size>Array::text_bytes)return std::unexpected(error::text_too_long);
            std::ranges::transform(input.substr(0,size),word.value.bytes.begin(),[](unsigned char c){return static_cast<char>(ascii_fold(c));});
            word.value.length=size;input.remove_prefix(size);
        }
        if(auto appended=result.template append<false>(std::string_view(word.value));!appended)return std::unexpected(appended.error());
        trim();if(input.empty())return result;
        if(!input.starts_with('.'))return strict?std::expected<Array,error>(std::unexpected(error::invalid_parameter)):result;
        input.remove_prefix(1);trim();
    }
}
template<class Target,class Source>constexpr std::expected<Target,error> text_array_cast(Source const& source) {
    static_assert(std::convertible_to<typename Target::element_type,std::string_view> && std::convertible_to<typename Source::element_type,std::string_view>);
    Target result;
    for(auto const& value:source.values()) {
        std::optional<typename Target::element_type> converted;
        if(value) {
            auto const text=std::string_view(*value);
            if(!valid_utf8(text))return std::unexpected(error::invalid_text_encoding);
            converted=typename Target::element_type(text);
        }
        if(auto appended=result.append(converted);!appended)return std::unexpected(appended.error());
    }
    return result;
}
}
