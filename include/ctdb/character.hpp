#pragma once
#include <string_view>
#include <compare>
#include <concepts>
#include <array>
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace ctdb {
// PostgreSQL quoted "char" is a single unsigned byte, distinct from SQL CHAR.
enum class internal_char : unsigned char {};
// A borrowed PostgreSQL bpchar value. Width belongs to the destination column,
// not the value type: expressions/CTEs may combine CHAR columns of different widths.
struct character_view {
    std::string_view bytes{};
    constexpr character_view() = default;
    constexpr character_view(std::string_view value) : bytes(value) {}
    constexpr character_view(char const* value) : bytes(value) {}
    constexpr std::string_view raw() const noexcept {return bytes;}
    constexpr std::string_view text() const noexcept {
        auto const end=bytes.find_last_not_of(' ');
        return end==bytes.npos ? std::string_view{} : bytes.substr(0,end+1);
    }
    constexpr operator std::string_view() const noexcept {return text();}
    constexpr std::size_t size() const noexcept {return bytes.size();}
    constexpr auto operator<=>(character_view const& other) const noexcept {return text()<=>other.text();}
    constexpr bool operator==(character_view const& other) const noexcept {return text()==other.text();}
    constexpr auto operator<=>(char const* other) const noexcept {return *this<=>character_view(other);}
    constexpr bool operator==(char const* other) const noexcept {return *this==character_view(other);}
    constexpr auto operator<=>(std::string_view other) const noexcept {return text()<=>other;}
    constexpr bool operator==(std::string_view other) const noexcept {return text()==other;}
};
// VARCHAR preserves every stored space. A distinct borrowed type keeps SQL
// result type metadata without carrying the destination's length in each value.
struct varchar_view {
    std::string_view bytes{};
    constexpr varchar_view()=default;
    constexpr varchar_view(std::string_view value):bytes(value){}
    constexpr varchar_view(char const* value):bytes(value){}
    constexpr operator std::string_view() const noexcept {return bytes;}
    constexpr std::string_view raw() const noexcept {return bytes;}
    constexpr std::size_t size() const noexcept {return bytes.size();}
    constexpr auto operator<=>(varchar_view const&) const=default;
    constexpr bool operator==(varchar_view const&) const=default;
    constexpr auto operator<=>(std::string_view other) const noexcept {return bytes<=>other;}
    constexpr bool operator==(std::string_view other) const noexcept {return bytes==other;}
    constexpr auto operator<=>(char const* other) const noexcept {return bytes<=>std::string_view(other);}
    constexpr bool operator==(char const* other) const noexcept {return bytes==std::string_view(other);}
};
struct name_view {
    std::string_view bytes{};
    static constexpr std::size_t byte_limit=63;
    constexpr name_view()=default;
    constexpr name_view(std::string_view text) {
        auto size=std::min(text.size(),byte_limit);
        if(size<text.size())while(size && (static_cast<unsigned char>(text[size])&0xc0)==0x80)--size;
        bytes=text.substr(0,size);
    }
    constexpr name_view(char const* text):name_view(std::string_view(text)){}
    constexpr operator std::string_view()const noexcept{return bytes;}
    constexpr std::string_view raw()const noexcept{return bytes;}
    constexpr std::size_t size()const noexcept{return bytes.size();}
    constexpr auto operator<=>(name_view const&)const=default;
    constexpr bool operator==(name_view const&)const=default;
    constexpr auto operator<=>(std::string_view other)const noexcept{return bytes<=>other;}
    constexpr bool operator==(std::string_view other)const noexcept{return bytes==other;}
    constexpr auto operator<=>(char const* other)const noexcept{return bytes<=>std::string_view(other);}
    constexpr bool operator==(char const* other)const noexcept{return bytes==std::string_view(other);}
};
constexpr auto operator<=>(varchar_view left,character_view right) noexcept {
    return character_view(left.raw()).text()<=>right.text();
}
constexpr bool operator==(varchar_view left,character_view right) noexcept {
    return character_view(left.raw()).text()==right.text();
}
// Computed strings own bounded bytes while retaining their SQL text semantics.
template<std::size_t Capacity,class View=std::string_view> struct text_value {
    std::array<char,Capacity> bytes;
    std::size_t length=0;
    constexpr text_value() noexcept {}
    constexpr text_value(text_value const& other):text_value(other.raw()){}
    constexpr text_value& operator=(text_value const& other) {
        if(this!=&other) {std::ranges::copy(other.raw(),bytes.begin());length=other.length;}
        return *this;
    }
    constexpr text_value(std::string_view value):length(value.size()) {
        if(value.size()>Capacity)throw std::length_error("ctdb: computed text capacity exceeded");
        std::ranges::copy(value,bytes.begin());
    }
    constexpr text_value(View value) requires (!std::same_as<View,std::string_view>) :text_value(value.raw()){}
    template<std::size_t Other,class OtherView>constexpr text_value(text_value<Other,OtherView> const& value):text_value([](auto const& source){
        if constexpr(std::same_as<View,OtherView>)return source.raw();
        else return std::string_view(source);
    }(value)){}
    constexpr std::string_view raw() const noexcept{return {bytes.data(),length};}
    constexpr operator std::string_view() const noexcept{return std::string_view(View(raw()));}
    constexpr operator View() const noexcept requires (!std::same_as<View,std::string_view>){return View(raw());}
    constexpr std::size_t size() const noexcept{return length;}
    constexpr auto operator<=>(std::string_view other) const noexcept{return std::string_view(*this)<=>other;}
    constexpr bool operator==(std::string_view other) const noexcept{return std::string_view(*this)==other;}
    template<std::size_t Other,class OtherView>constexpr auto operator<=>(text_value<Other,OtherView> const& other) const noexcept{return View(raw())<=>OtherView(other.raw());}
    template<std::size_t Other,class OtherView>constexpr bool operator==(text_value<Other,OtherView> const& other) const noexcept{return View(raw())==OtherView(other.raw());}
};
namespace detail {
constexpr internal_char internal_char_input(std::string_view value) {
    auto octal=[](char c){return c>='0' && c<='7';};
    if(value.size()==4 && value.front()=='\\' && std::ranges::all_of(value.substr(1),octal))
        return static_cast<internal_char>(static_cast<unsigned char>((value[1]-'0')*64+(value[2]-'0')*8+value[3]-'0'));
    return static_cast<internal_char>(value.empty()?0:static_cast<unsigned char>(value.front()));
}
constexpr text_value<4> internal_char_text(internal_char value) {
    text_value<4> result;auto const byte=std::to_underlying(value);
    if(byte>=128) {
        result.bytes={'\\',static_cast<char>('0'+(byte>>6)),static_cast<char>('0'+((byte>>3)&7)),static_cast<char>('0'+(byte&7))};
        result.length=4;
    } else if(byte) {result.bytes[0]=static_cast<char>(byte);result.length=1;}
    return result;
}
}
struct character_limit {std::size_t value;};
namespace detail {
template<std::size_t N,class View>constexpr std::string_view raw_text(text_value<N,View> const& value) noexcept{return value.raw();}
constexpr std::string_view raw_text(std::string_view value) noexcept {return value;}
constexpr std::string_view raw_text(character_view value) noexcept {return value.raw();}
constexpr std::string_view raw_text(name_view value) noexcept{return value.raw();}
constexpr std::string_view raw_text(varchar_view value) noexcept {return value.raw();}
}
}
