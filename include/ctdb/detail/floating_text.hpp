#pragma once
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <compare>
#include <string_view>
#include <type_traits>

namespace ctdb::detail {
// A decimal equals a binary rounding boundary iff its normalized odd integer
// and power of two match that boundary. Cancel powers of five without wider
// floating arithmetic, locale conversions, allocation or decimal scratch limbs.
struct binary_decimal {
    std::uint64_t odd;int power;
    constexpr auto operator<=>(binary_decimal const&)const=default;
};
constexpr std::optional<binary_decimal> decimal_binary(std::string_view text) {
    if(text.starts_with('-'))text.remove_prefix(1);
    std::uint64_t coefficient{};int exponent{},fraction{};bool point=false;
    auto const end=text.find('e');auto const mantissa=text.substr(0,end);
    for(char c:mantissa) {
        if(c=='.') {point=true;continue;}
        auto const digit=static_cast<unsigned>(c-'0');
        if(digit>9 || coefficient>(std::numeric_limits<std::uint64_t>::max()-digit)/10)return std::nullopt;
        coefficient=coefficient*10+digit;if(point)++fraction;
    }
    if(!coefficient)return std::nullopt;
    if(end!=text.npos) {
        auto suffix=text.substr(end+1);if(suffix.starts_with('+'))suffix.remove_prefix(1);
        auto const parsed=std::from_chars(suffix.data(),suffix.data()+suffix.size(),exponent);
        if(parsed.ec!=std::errc{} || parsed.ptr!=suffix.data()+suffix.size())return std::nullopt;
    }
    exponent-=fraction;
    auto const twos=std::countr_zero(coefficient);coefficient>>=twos;
    if(exponent>=0) {
        for(int i=0;i<exponent;++i) {
            if(coefficient>std::numeric_limits<std::uint64_t>::max()/5)return std::nullopt;
            coefficient*=5;
        }
    } else for(int i=0;i>exponent;--i) {
        if(coefficient%5)return std::nullopt;
        coefficient/=5;
    }
    return binary_decimal{coefficient,exponent+twos};
}
template<std::floating_point Float>constexpr bool floating_text_midpoint(Float value,std::string_view text) {
    static_assert(std::same_as<Float,float> || std::same_as<Float,double>);
    using Bits=std::conditional_t<std::same_as<Float,float>,std::uint32_t,std::uint64_t>;
    constexpr int digits=std::numeric_limits<Float>::digits-1;
    constexpr int exponent_bits=sizeof(Float)*8-digits-1,bias=(1<<(exponent_bits-1))-1;
    auto const decimal=decimal_binary(text);if(!decimal)return false;
    auto const bits=std::bit_cast<Bits>(value);
    auto const exponent=static_cast<int>((bits>>digits)&((Bits{1}<<exponent_bits)-1));
    auto const fraction=bits&((Bits{1}<<digits)-1);
    if(!exponent && !fraction)return false;
    auto const significand=static_cast<std::uint64_t>(fraction)+(exponent?std::uint64_t{1}<<digits:0);
    auto const power=(exponent?exponent:1)-bias-digits;
    if(*decimal==binary_decimal{2*significand+1,power-1})return true;
    // At normal powers of two the preceding gap is half the following gap.
    return *decimal==(exponent>1 && !fraction?binary_decimal{4*significand-1,power-2}
        :binary_decimal{2*significand-1,power-1});
}
constexpr int floating_text_digits(std::string_view text) {
    int digits{},trailing{};bool leading=true;
    for(char c:text.substr(0,text.find('e')))if(c>='0' && c<='9') {
        if(leading && c=='0')continue;
        leading=false;++digits;trailing=c=='0'?trailing+1:0;
    }
    return std::max(1,digits-trailing);
}
template<std::floating_point Float>std::to_chars_result format_floating(Float value,char* first,char* last) {
    if(std::isfinite(value)) {
        auto const magnitude=std::abs(value);
        constexpr auto upper=std::same_as<Float,float>?Float(1e6):Float(1e15);
        auto const format=magnitude==0 || (magnitude>=Float(1e-4) && magnitude<upper)
            ?std::chars_format::fixed:std::chars_format::scientific;
        auto written=std::to_chars(first,last,value,format);
        if(written.ec!=std::errc{} || !floating_text_midpoint(value,{first,written.ptr}))return written;
        // PostgreSQL excludes decimal midpoints to avoid ties-to-even dependence
        // in downstream readers. Ask charconv for the first interior spelling.
        auto const minimum=floating_text_digits({first,written.ptr})+1;
        for(int precision=minimum;precision<=std::numeric_limits<Float>::max_digits10;++precision) {
            written=std::to_chars(first,last,value,std::chars_format::scientific,precision-1);
            if(written.ec!=std::errc{})return written;
            if(!floating_text_midpoint(value,{first,written.ptr})) {
                if(format==std::chars_format::fixed) {
                    auto const text=std::string_view(first,written.ptr);auto suffix=text.substr(text.find('e')+1);
                    if(suffix.starts_with('+'))suffix.remove_prefix(1);
                    int exponent{};auto const parsed=std::from_chars(suffix.data(),suffix.data()+suffix.size(),exponent);
                    if(parsed.ec!=std::errc{})return {last,parsed.ec};
                    return std::to_chars(first,last,value,format,std::max(0,precision-1-exponent));
                }
                return written;
            }
        }
        return written;
    }
    std::string_view text=std::isnan(value)?"NaN":value<0?"-Infinity":"Infinity";
    if(static_cast<std::size_t>(last-first)<text.size())return {last,std::errc::value_too_large};
    return {std::ranges::copy(text,first).out,{}};
}
}
