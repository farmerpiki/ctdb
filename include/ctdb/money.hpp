#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <compare>
#include <cstdint>
#include <expected>
#include <limits>
#include <ranges>
#include <span>
#include <string_view>

namespace ctdb {
// MONEY has a fixed C-locale scale of two; its arithmetic never converts an
// integer divisor or multiplier through floating point.
struct money_value {
    std::int64_t cents{};
    static constexpr std::size_t text_capacity=32,storage_bytes=8;
    static constexpr unsigned storage_code=42;
    constexpr auto operator<=>(money_value const&)const=default;
    constexpr std::uint64_t storage_bits()const{return std::bit_cast<std::uint64_t>(cents);}
    static constexpr money_value from_storage(std::uint64_t bits){return {std::bit_cast<std::int64_t>(bits)};}
    constexpr std::uint64_t magnitude()const{return cents<0?std::uint64_t{0}-static_cast<std::uint64_t>(cents):static_cast<std::uint64_t>(cents);}
    constexpr std::to_chars_result to_chars(char* first,char* last)const {
        std::array<char,text_capacity> buffer;auto out=buffer.begin();
        if(cents<0)*out++='-';
        *out++='$';
        std::array<char,20> digits;auto const written=std::to_chars(digits.data(),digits.data()+digits.size(),magnitude()/100);
        if(written.ec!=std::errc{})return {last,written.ec};
        auto const end=written.ptr;
        auto const size=static_cast<std::size_t>(end-digits.data());
        for(std::size_t i=0;i<size;++i){*out++=digits[i];if(i+1<size && (size-i-1)%3==0)*out++=',';}
        *out++='.';*out++=static_cast<char>('0'+magnitude()%100/10);*out++=static_cast<char>('0'+magnitude()%10);
        auto const count=static_cast<std::size_t>(out-buffer.begin());
        if(static_cast<std::size_t>(last-first)<count)return {last,std::errc::value_too_large};
        return {std::ranges::copy(std::span(buffer).first(count),first).out,{}};
    }
    static constexpr std::expected<money_value,std::errc> parse(std::string_view text) {
        auto space=[](char c){return c==' ' || (c>='\t' && c<='\r');};
        auto trim=[&]{while(!text.empty() && space(text.front()))text.remove_prefix(1);};
        auto currency=[&]{trim();if(text.starts_with('$'))text.remove_prefix(1);trim();};
        currency();bool negative=text.starts_with('-') || text.starts_with('(');
        if(negative || text.starts_with('+'))text.remove_prefix(1);
        currency();
        constexpr auto limit=std::uint64_t{1}<<63;
        std::uint64_t value{};unsigned fraction{};bool point=false;
        auto append=[&](unsigned digit){if(value>(limit-digit)/10)return false;value=value*10+digit;return true;};
        while(!text.empty()) {
            auto const c=text.front();
            if(c>='0' && c<='9' && (!point || fraction<2)) {
                if(!append(c-'0'))return std::unexpected(std::errc::result_out_of_range);
                if(point)++fraction;
            } else if(c=='.' && !point)point=true;
            else if(c!=',')break;
            text.remove_prefix(1);
        }
        if(!text.empty() && text.front()>='5' && text.front()<='9') {
            if(value==limit)return std::unexpected(std::errc::result_out_of_range);
            ++value;
        }
        for(;fraction<2;++fraction)if(!append(0))return std::unexpected(std::errc::result_out_of_range);
        while(!text.empty() && text.front()>='0' && text.front()<='9')text.remove_prefix(1);
        for(char c:text) {
            if(c=='-')negative=true;
            else if(!space(c) && c!=')' && c!='+' && c!='$')return std::unexpected(std::errc::invalid_argument);
        }
        if(value==limit)return negative?std::expected<money_value,std::errc>(money_value{std::numeric_limits<std::int64_t>::min()}):std::unexpected(std::errc::result_out_of_range);
        auto const signed_value=static_cast<std::int64_t>(value);return money_value{negative?-signed_value:signed_value};
    }
};
}
