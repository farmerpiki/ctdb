#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <compare>
#include <concepts>
#include <cstdint>
#include <expected>
#include <meta>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <stdexcept>
#include <limits>

namespace ctdb {
enum class bit_error {invalid,length};
struct bit_input {
    std::string_view digits;
    std::size_t count{};
    bool hex{};
    std::optional<char> invalid{};
};
constexpr unsigned bit_digit(char c,bool hex) {
    if(c>='0' && c<=(hex?'9':'1'))return c-'0';
    if(hex && c>='a' && c<='f')return c-'a'+10;
    if(hex && c>='A' && c<='F')return c-'A'+10;
    return 16;
}
constexpr bit_input inspect_bits(std::string_view text) {
    bool const hex=text.starts_with('x') || text.starts_with('X');
    if(hex || text.starts_with('b') || text.starts_with('B'))text.remove_prefix(1);
    bit_input result{text,text.size(),hex};
    if(hex) {
        if(text.size()>std::numeric_limits<std::size_t>::max()/4)return {text,0,hex,'?'};
        result.count*=4;
    }
    for(char c:text)if(bit_digit(c,hex)==16){result.invalid=c;break;}
    return result;
}
// Read-only packed storage. Slices retain their parent's bytes and bit offset.
struct bit_span {
    std::span<unsigned char const> bytes;
    std::size_t size{},offset{};
    constexpr bool operator[](std::size_t i)const{return (bytes[(offset+i)/8]>>(7-(offset+i)%8))&1;}
    constexpr bit_span slice(std::size_t first,std::size_t count)const{return {bytes,count,offset+first};}
    constexpr std::strong_ordering compare(bit_span other)const {
        auto const common=std::min(size,other.size);std::size_t start{};
        if(!offset && !other.offset) {
            auto const count=common/8;
            auto const difference=std::ranges::mismatch(bytes.first(count),other.bytes.first(count));
            if(difference.in1!=bytes.begin()+static_cast<std::ptrdiff_t>(count))return *difference.in1<=>*difference.in2;
            start=count*8;
        }
        for(auto i=start;i<common;++i)if((*this)[i]!=other[i])return (*this)[i]<=>other[i];
        return size<=>other.size;
    }
};
template<std::size_t Capacity,bool Varying=false>struct bit_string {
    static_assert(Capacity>0 && Capacity<=1048576);
    static constexpr auto capacity=Capacity;
    static constexpr bool varying=Varying;
    static constexpr std::size_t text_capacity=Capacity;
    std::array<unsigned char,(Capacity+7)/8> bytes{};
    using size_type=std::conditional_t<(Capacity<=65535),std::uint16_t,std::uint32_t>;
    size_type length=Varying?0:Capacity;
    constexpr bit_span view()const{return {std::span(bytes).first((length+7)/8),length};}
    constexpr std::size_t size()const{return length;}
    constexpr bool operator[](std::size_t i)const{return view()[i];}
    constexpr void set(std::size_t i,bool value){auto const mask=static_cast<unsigned char>(1u<<(7-i%8));bytes[i/8]=static_cast<unsigned char>(value?bytes[i/8]|mask:bytes[i/8]&~mask);}
    constexpr bit_string()=default;
    constexpr bit_string(bit_span source){if(source.size>Capacity)throw std::length_error("ctdb: bit storage capacity");length=static_cast<size_type>(source.size);for(std::size_t i=0;i<source.size;++i)set(i,source[i]);}
    template<std::size_t N,bool V>constexpr bit_string(bit_string<N,V> const& other):bit_string(other.view()){}
    template<std::size_t N,bool V>constexpr auto operator<=>(bit_string<N,V> const& other)const{return view().compare(other.view());}
    template<std::size_t N,bool V>constexpr bool operator==(bit_string<N,V> const& other)const{return (view().compare(other.view())==0);}
    static constexpr std::expected<bit_string,bit_error> parse(std::string_view text,std::size_t width=0,bool truncate=false,bool exact=false) {
        auto const input=inspect_bits(text);
        if(input.invalid)return std::unexpected(bit_error::invalid);
        auto const limit=width?width:Capacity;
        if(limit>Capacity || (!truncate && ((exact && input.count!=limit) || input.count>limit)))return std::unexpected(bit_error::length);
        bit_string result;
        result.length=static_cast<size_type>(exact && truncate?limit:std::min(input.count,limit));
        for(std::size_t i=0,n=std::min(input.count,limit);i<n;++i) {
            unsigned const step=input.hex?4:1;
            auto const digit=bit_digit(input.digits[i/step],input.hex);
            result.set(i,(digit>>(step-i%step-1))&1);
        }
        return result;
    }
    constexpr bool canonical()const {
        if(length>Capacity)return false;
        auto const used=(length+7)/8;
        if(length%8 && (bytes[used-1]&((1u<<(8-length%8))-1)))return false;
        return std::ranges::all_of(std::span(bytes).subspan(used),[](auto byte){return byte==0;});
    }
    constexpr std::to_chars_result to_chars(char* first,char* last)const {
        if(static_cast<std::size_t>(last-first)<length)return {last,std::errc::value_too_large};
        for(std::size_t i=0;i<length;++i)*first++=(*this)[i]?'1':'0';
        return {first,{}};
    }
    constexpr std::uint64_t hash()const {
        std::uint64_t h=14695981039346656037ull;
        for(auto byte:std::span(bytes).first((length+7)/8)){h^=byte;h*=1099511628211ull;}return h^length;
    }
};
namespace detail {
template<class T>inline constexpr bool is_packed_bits=false;
template<std::size_t N,bool V>inline constexpr bool is_packed_bits<bit_string<N,V>> = true;
template<class T>concept packed_bits=is_packed_bits<std::remove_cvref_t<T>>;
consteval bool bit_type(std::meta::info type){type=std::meta::dealias(type);return type!=std::meta::info{} && std::meta::has_template_arguments(type) && std::meta::template_of(type)==^^bit_string;}
consteval std::size_t bit_capacity(std::meta::info type){return std::meta::extract<std::size_t>(std::meta::template_arguments_of(std::meta::dealias(type))[0]);}
consteval bool bit_varying(std::meta::info type){return std::meta::extract<bool>(std::meta::template_arguments_of(std::meta::dealias(type))[1]);}
consteval auto bit_type_for(std::size_t capacity,bool varying=false){return std::meta::substitute(^^bit_string,{std::meta::reflect_constant(std::max(capacity,std::size_t{1})),std::meta::reflect_constant(varying)});}
}
}
