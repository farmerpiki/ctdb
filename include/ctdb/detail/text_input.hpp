#pragma once
#include <ctdb/ctdb.hpp>
#include <algorithm>
#include <charconv>
#include <concepts>
#include <stdckdint.h>
#include <limits>
#include <string_view>
#include <utility>

namespace ctdb::detail {
constexpr bool input_space(char c) {return scalar_input_space(c);}
constexpr std::string_view trim_input(std::string_view text) {return scalar_trim(text);}
// The common decimal path delegates to charconv. PostgreSQL additionally accepts
// leading '+', radix prefixes and digit separators; the slow path keeps its
// syntax/overflow ordering without copying or normalizing the input string.
template<std::signed_integral T>
constexpr std::expected<T,error> integer_input(std::string_view text) {
    text=trim_input(text);
    if(text.empty())return std::unexpected(error::invalid_text_representation);
    T direct{};
    auto const parsed=std::from_chars(text.data(),text.data()+text.size(),direct);
    if(parsed.ec==std::errc{} && parsed.ptr==text.data()+text.size())return direct;
    bool const negative=text.front()=='-';
    if(negative || text.front()=='+')text.remove_prefix(1);
    unsigned base=10;
    if(text.size()>=2 && text.front()=='0') {
        switch(text[1]) {
        case 'x':case 'X':base=16;break;
        case 'o':case 'O':base=8;break;
        case 'b':case 'B':base=2;break;
        default:break;
        }
        if(base!=10)text.remove_prefix(2);
    }
    constexpr auto limit=std::uint64_t(std::numeric_limits<T>::max())+1;
    std::uint64_t magnitude{};
    bool digit_seen=false,separator=false;
    for(char const c:text) {
        if(c=='_') {
            if(separator || (!digit_seen && base==10))return std::unexpected(error::invalid_text_representation);
            separator=true;continue;
        }
        unsigned digit{};
        auto const parsed_digit=std::from_chars(&c,&c+1,digit,base);
        if(parsed_digit.ec!=std::errc{})return std::unexpected(error::invalid_text_representation);
        if(magnitude>limit/base)return std::unexpected(error::numeric_overflow);
        magnitude=magnitude*base+digit;
        digit_seen=true;separator=false;
    }
    if(!digit_seen || separator)return std::unexpected(error::invalid_text_representation);
    if(magnitude>limit || (!negative && magnitude==limit))return std::unexpected(error::numeric_overflow);
    if(negative && magnitude==limit)return std::numeric_limits<T>::min();
    auto const value=static_cast<T>(magnitude);
    return negative?static_cast<T>(-value):value;
}
constexpr std::expected<bool,error> boolean_input(std::string_view text) {
    text=trim_input(text);
    if(text=="1")return true;
    if(text=="0")return false;
    if(text.empty())return std::unexpected(error::invalid_text_representation);
    struct spelling {std::string_view word;bool value;std::size_t minimum;};
    constexpr spelling spellings[]{{"true",true,1},{"false",false,1},{"yes",true,1},{"no",false,1},{"on",true,2},{"off",false,2}};
    for(auto const& [word,value,minimum]:spellings) {
        if(text.size()<minimum || text.size()>word.size())continue;
        if(std::ranges::equal(text,word.substr(0,text.size()),{},[](unsigned char c){return ascii_fold(c);}))return value;
    }
    return std::unexpected(error::invalid_text_representation);
}
template<class T>constexpr std::expected<T,error> text_input(std::string_view text) {
    if constexpr(std::same_as<T,bool>)return boolean_input(text);
    else if constexpr(requires {{T::parse(text)} -> std::same_as<std::expected<T,std::errc>>;})return T::parse(text).transform_error([](std::errc failure){return failure==std::errc::result_out_of_range?error::numeric_overflow:error::invalid_text_representation;});
    else return integer_input<T>(text);
}
// Keep the checked value conversion independent of SQL nullability and ASTs.
template<class Target,class Source>
constexpr std::expected<Target,error> fixed_scalar_cast(Source const& value) {
    if constexpr(std::same_as<Target,Source>)return value;
    else if constexpr(std::convertible_to<Source,std::string_view>)return text_input<Target>(std::string_view(value));
    else if constexpr(std::same_as<Target,money_value>) {
        if constexpr(std::signed_integral<Source>) {
            std::int64_t cents{};if(ckd_mul(&cents,value,100))return std::unexpected(error::numeric_overflow);return money_value{cents};
        } else return value.template scaled_integer<std::int64_t>(2).transform([](auto cents){return money_value{cents};}).transform_error([](auto){return error::numeric_overflow;});
    } else if constexpr(std::same_as<Source,money_value>)return Target::from_scaled(value.cents,2);
    else if constexpr(std::same_as<Target,macaddr8_value> && std::same_as<Source,macaddr_value>)return widen_mac(value);
    else if constexpr(std::same_as<Target,macaddr_value> && std::same_as<Source,macaddr8_value>)
        return narrow_mac(value).transform_error([](auto){return error::numeric_overflow;});
    else if constexpr(std::same_as<Target,oid_value>) {
        if constexpr(sizeof(Source)>sizeof(std::uint32_t))
            if(!std::in_range<std::uint32_t>(value))return std::unexpected(error::numeric_overflow);
        return oid_value{static_cast<std::uint32_t>(value)};
    } else if constexpr(std::same_as<Target,std::int32_t>)return std::bit_cast<std::int32_t>(value.value);
    else {
        static_assert(std::same_as<Source,oid_value> && std::same_as<Target,std::int64_t>);
        return static_cast<std::int64_t>(value.value);
    }
}
}
