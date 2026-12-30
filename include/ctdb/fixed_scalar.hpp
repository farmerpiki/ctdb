#pragma once
#include <ctdb/money.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <compare>
#include <concepts>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <meta>
#include <ranges>
#include <span>
#include <string_view>

namespace ctdb {
namespace detail {
constexpr bool scalar_input_space(char c) {return c==' ' || (c>='\t' && c<='\r');}
constexpr std::string_view scalar_trim(std::string_view text) {
    while(!text.empty() && scalar_input_space(text.front()))text.remove_prefix(1);
    while(!text.empty() && scalar_input_space(text.back()))text.remove_suffix(1);
    return text;
}
struct oid_token {std::uint32_t value;std::size_t consumed;};
// OID uses base-zero notation and PostgreSQL's legacy uint64/sign-extension
// acceptance rules, unlike SQL's signed integer input.
constexpr std::expected<oid_token,std::errc> parse_oid_token(std::string_view text,bool require_end=false) {
    auto remaining=text;
    while(!remaining.empty() && scalar_input_space(remaining.front()))remaining.remove_prefix(1);
    bool const negative=remaining.starts_with('-');
    if(negative || remaining.starts_with('+'))remaining.remove_prefix(1);
    if(remaining.empty())return std::unexpected(std::errc::invalid_argument);
    int base=10;
    if(remaining.starts_with('0')) {
        base=8;
        if(remaining.size()>2 && (remaining[1]=='x' || remaining[1]=='X' || remaining[1]=='b' || remaining[1]=='B')) {
            auto const radix=remaining[1]=='x' || remaining[1]=='X'?16:2;
            unsigned digit{};
            if(std::from_chars(remaining.data()+2,remaining.data()+3,digit,radix).ec==std::errc{}) {
                base=radix;remaining.remove_prefix(2);
            }
        }
    }
    std::uint64_t magnitude{};
    auto const parsed=std::from_chars(remaining.data(),remaining.data()+remaining.size(),magnitude,base);
    if(parsed.ec!=std::errc{})return std::unexpected(parsed.ec);
    if(require_end && !scalar_trim(std::string_view(parsed.ptr,remaining.data()+remaining.size())).empty())return std::unexpected(std::errc::invalid_argument);
    auto const bits=negative?std::uint64_t{0}-magnitude:magnitude;
    auto const value=static_cast<std::uint32_t>(bits);
    auto const sign_extended=static_cast<std::uint64_t>(std::bit_cast<std::int32_t>(value));
    if(bits!=value && bits!=sign_extended)return std::unexpected(std::errc::result_out_of_range);
    return oid_token{value,static_cast<std::size_t>(parsed.ptr-text.data())};
}
}
struct oid_value {
    std::uint32_t value{};
    static constexpr std::size_t text_capacity=10,storage_bytes=4;
    static constexpr unsigned storage_code=12;
    constexpr auto operator<=>(oid_value const&) const=default;
    static constexpr std::expected<oid_value,std::errc> parse(std::string_view text) {
        auto const parsed=detail::parse_oid_token(text,true);
        if(!parsed)return std::unexpected(parsed.error());
        return oid_value{parsed->value};
    }
    constexpr std::to_chars_result to_chars(char* first,char* last)const {return std::to_chars(first,last,value);}
    constexpr std::uint64_t storage_bits()const{return value;}
    static constexpr oid_value from_storage(std::uint64_t bits){return {static_cast<std::uint32_t>(bits)};}
};
// PostgreSQL logical WAL positions are unsigned 64-bit values. This type is
// independent of ctdb's physical WAL layout and never allocates.
struct pg_lsn_value {
    std::uint64_t value{};
    static constexpr std::size_t text_capacity=17,storage_bytes=8;
    static constexpr unsigned storage_code=44;
    constexpr auto operator<=>(pg_lsn_value const&)const=default;
    constexpr std::uint64_t storage_bits()const {return value;}
    static constexpr pg_lsn_value from_storage(std::uint64_t bits) {return {bits};}
    static constexpr std::expected<pg_lsn_value,std::errc> parse(std::string_view text) {
        auto const slash=static_cast<std::size_t>(std::ranges::distance(text.begin(),std::ranges::find_if(text,[](char c){return c=='/';})));
        if(slash==text.size() || slash==0 || slash>8 || text.size()-slash-1==0 || text.size()-slash-1>8)return std::unexpected(std::errc::invalid_argument);
        std::array<std::uint32_t,2> halves{};
        std::array parts{text.substr(0,slash),text.substr(slash+1)};
        for(std::size_t i=0;i<parts.size();++i) {
            auto const part=parts[i];auto const parsed=std::from_chars(part.data(),part.data()+part.size(),halves[i],16);
            if(parsed.ec!=std::errc{} || parsed.ptr!=part.data()+part.size())return std::unexpected(std::errc::invalid_argument);
        }
        return pg_lsn_value{static_cast<std::uint64_t>(halves[0])<<32 | halves[1]};
    }
    constexpr std::to_chars_result to_chars(char* first,char* last)const {
        auto const high=std::to_chars(first,last,value>>32,16);if(high.ec!=std::errc{})return high;
        if(high.ptr==last)return {last,std::errc::value_too_large};
        *high.ptr='/';auto const low=std::to_chars(high.ptr+1,last,value&0xFFFFFFFF,16);
        if(low.ec!=std::errc{})return low;
        std::ranges::transform(std::span(first,low.ptr),first,[](char c){return c>='a' && c<='f'?static_cast<char>(c+'A'-'a'):c;});
        return low;
    }
};
template<std::size_t Bytes>struct mac_address {
    static_assert(Bytes==6 || Bytes==8);
    std::array<unsigned char,Bytes> bytes{};
    static constexpr std::size_t text_capacity=3*Bytes-1,storage_bytes=Bytes;
    static constexpr unsigned storage_code=Bytes==6?13:14;
    constexpr auto operator<=>(mac_address const&)const=default;
    constexpr std::uint64_t storage_bits()const {
        std::uint64_t result{};
        for(auto byte:bytes)result=(result<<8)|byte;
        return result;
    }
    static constexpr mac_address from_storage(std::uint64_t bits) {
        mac_address result;
        for(auto& byte:result.bytes | std::views::reverse){byte=static_cast<unsigned char>(bits);bits>>=8;}
        return result;
    }
    constexpr std::to_chars_result to_chars(char* first,char* last)const {
        if(static_cast<std::size_t>(last-first)<text_capacity)return {last,std::errc::value_too_large};
        auto out=first;
        for(auto byte:bytes) {
            auto const converted=std::to_chars(out,out+2,byte,16);
            if(converted.ptr==out+1){out[1]=out[0];out[0]='0';}
            out+=2;if(out<first+text_capacity)*out++=':';
        }
        return {out,{}};
    }
    static constexpr std::expected<mac_address,std::errc> parse(std::string_view text);
    constexpr mac_address truncated()const {
        auto result=*this;std::ranges::fill(std::span(result.bytes).subspan(3),0);return result;
    }
    constexpr mac_address set7bit()const requires(Bytes==8) {auto result=*this;result.bytes[0]|=2;return result;}
    constexpr mac_address operator~()const {
        auto result=*this;std::ranges::transform(bytes,result.bytes.begin(),[](auto byte){return static_cast<unsigned char>(~byte);});return result;
    }
    constexpr mac_address operator&(mac_address const& other)const {
        mac_address result;std::ranges::transform(bytes,other.bytes,result.bytes.begin(),std::bit_and{});return result;
    }
    constexpr mac_address operator|(mac_address const& other)const {
        mac_address result;std::ranges::transform(bytes,other.bytes,result.bytes.begin(),std::bit_or{});return result;
    }
};
using macaddr_value=mac_address<6>;
using macaddr8_value=mac_address<8>;
constexpr macaddr8_value widen_mac(macaddr_value value) {
    macaddr8_value result;
    std::ranges::copy(std::span(value.bytes).first(3),result.bytes.begin());
    result.bytes[3]=255;result.bytes[4]=254;
    std::ranges::copy(std::span(value.bytes).subspan(3),result.bytes.begin()+5);
    return result;
}
constexpr std::expected<macaddr_value,std::errc> narrow_mac(macaddr8_value value) {
    if(value.bytes[3]!=255 || value.bytes[4]!=254)return std::unexpected(std::errc::invalid_argument);
    macaddr_value result;
    std::ranges::copy(std::span(value.bytes).first(3),result.bytes.begin());
    std::ranges::copy(std::span(value.bytes).subspan(5),result.bytes.begin()+3);
    return result;
}
namespace detail {
// Match MACADDR's seven notation layouts using charconv rather than sscanf.
// An octet can be wider than two digits in the six colon/hyphen groups.
constexpr std::expected<macaddr_value,std::errc> parse_mac48(std::string_view input) {
    constexpr std::array<std::string_view,7> separators{":::::","-----","  :  ","  -  "," . . "," - - ","     "};
    for(auto layout:separators) {
        auto text=scalar_trim(input);macaddr_value result;bool matched=true,overflow=false;
        for(std::size_t i=0;i<6 && matched;++i) {
            while(!text.empty() && scalar_input_space(text.front()))text.remove_prefix(1);
            bool const negative=text.starts_with('-');
            std::size_t prefix=(negative || text.starts_with('+'))?1:0;
            auto digits=text.substr(prefix);
            if(digits.size()>2 && digits[0]=='0' && (digits[1]=='x' || digits[1]=='X'))prefix+=2;
            digits=text.substr(prefix);
            if(layout!=":::::" && layout!="-----") {
                if(prefix>=2){matched=false;break;}
                digits=digits.substr(0,2-prefix);
            }
            std::uint64_t octet{};auto const parsed=std::from_chars(digits.data(),digits.data()+digits.size(),octet,16);
            if(parsed.ec==std::errc::invalid_argument){matched=false;break;}
            // PostgreSQL's six-byte reader narrows each hexadecimal group to
            // uint32 before its octet range check, including a leading sign.
            auto const bits=static_cast<std::uint32_t>(octet);
            auto const narrowed=negative?std::uint32_t{0}-bits:bits;
            overflow|=parsed.ec==std::errc::result_out_of_range || narrowed>255;
            result.bytes[i]=static_cast<unsigned char>(narrowed);
            text.remove_prefix(prefix+static_cast<std::size_t>(parsed.ptr-digits.data()));
            if(i<5 && layout[i]!=' ') {
                if(!text.starts_with(layout[i]))matched=false;
                else text.remove_prefix(1);
            }
        }
        if(matched && scalar_trim(text).empty()) {
            if(overflow)return std::unexpected(std::errc::result_out_of_range);
            return result;
        }
    }
    return std::unexpected(std::errc::invalid_argument);
}
constexpr std::expected<macaddr8_value,std::errc> parse_mac64(std::string_view text) {
    while(!text.empty() && scalar_input_space(text.front()))text.remove_prefix(1);
    macaddr8_value result;std::size_t count{};char separator{};
    while(text.size()>=2 && count<8) {
        unsigned byte{};auto const parsed=std::from_chars(text.data(),text.data()+2,byte,16);
        if(parsed.ec!=std::errc{} || parsed.ptr!=text.data()+2)return std::unexpected(std::errc::invalid_argument);
        result.bytes[count++]=static_cast<unsigned char>(byte);text.remove_prefix(2);
        if(!text.empty() && (text.front()==':' || text.front()=='-' || text.front()=='.')) {
            if(separator && separator!=text.front())return std::unexpected(std::errc::invalid_argument);
            separator=text.front();text.remove_prefix(1);
        }
        if((count==6 || count==8) && !text.empty() && scalar_input_space(text.front())) {
            if(!scalar_trim(text).empty())return std::unexpected(std::errc::invalid_argument);
            text={};
        }
    }
    // PostgreSQL's EUI-64 reader stops when fewer than two bytes remain.
    // Preserve its accepted trailing single-byte spelling for dump/import.
    if(text.size()>1 || (count!=6 && count!=8))return std::unexpected(std::errc::invalid_argument);
    if(count==6) {
        macaddr_value shorter;std::ranges::copy(std::span(result.bytes).first(6),shorter.bytes.begin());
        return widen_mac(shorter);
    }
    return result;
}
}
template<std::size_t Bytes>constexpr std::expected<mac_address<Bytes>,std::errc> mac_address<Bytes>::parse(std::string_view text) {
    if constexpr(Bytes==6)return detail::parse_mac48(text);
    else return detail::parse_mac64(text);
}
namespace detail {
template<class... Values>struct fixed_scalar_registry {
    static constexpr std::array types{std::meta::dealias(^^Values)...};
    template<class T>static constexpr bool contains=(std::same_as<T,Values> || ...);
};
using fixed_scalars=fixed_scalar_registry<money_value,oid_value,macaddr_value,macaddr8_value,pg_lsn_value>;
inline constexpr auto fixed_scalar_types=fixed_scalars::types;
consteval bool fixed_scalar_type(std::meta::info type) {return std::ranges::contains(fixed_scalar_types,std::meta::dealias(type));}
template<class T>concept fixed_scalar=fixed_scalars::template contains<T>;
consteval bool mac_scalar_type(std::meta::info type){return type==std::meta::dealias(^^macaddr_value) || type==std::meta::dealias(^^macaddr8_value);}
consteval bool valid_fixed_scalar_input(std::meta::info type,std::string_view text) {
    template for (constexpr auto candidate:fixed_scalar_types) {
        using Value=[:candidate:];
        if(type==candidate)return bool(Value::parse(text));
    }
    return false;
}
}
}
