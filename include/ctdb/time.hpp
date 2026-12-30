#pragma once
#include <compare>
#include <cstdint>
#include <expected>
#include <string_view>
#include <array>
#include <charconv>
#include <algorithm>
#include <ranges>
#include <span>
#include <cmath>
#include <optional>

namespace ctdb {
// PostgreSQL TIME WITHOUT TIME ZONE has microsecond resolution and admits
// 24:00:00 as a distinct endpoint.  The representation is stable and inline.
struct time_value {
    std::int64_t microseconds{};
    constexpr auto operator<=>(time_value const&) const = default;
};
inline std::optional<time_value> make_time(std::int32_t hour,std::int32_t minute,double second) {
    if(hour<0 || hour>24 || minute<0 || minute>59 || !std::isfinite(second) || second<0 || second>60 || (hour==24 && (minute!=0 || second!=0)))return {};
    // PostgreSQL uses nearest-even rounding for fractional seconds.
    auto const microseconds=static_cast<std::int64_t>(std::nearbyint(second*1'000'000));
    return time_value{static_cast<std::int64_t>(hour)*3'600'000'000+static_cast<std::int64_t>(minute)*60'000'000+microseconds};
}
struct time_text {
    std::array<char,16> bytes{};
    std::uint8_t length{};
    constexpr std::string_view view() const {return {bytes.data(),length};}
};
constexpr time_text format_time(time_value value) {
    time_text result;
    auto write_two=[&](std::int64_t part,std::size_t at) {
        auto const converted=std::to_chars(result.bytes.data()+at,result.bytes.data()+at+2,part);
        if(converted.ptr==result.bytes.data()+at+1) {
            result.bytes[at+1]=result.bytes[at];result.bytes[at]='0';
        }
    };
    auto rem=value.microseconds;
    write_two(rem/3'600'000'000,0);rem%=3'600'000'000;
    result.bytes[2]=':';write_two(rem/60'000'000,3);rem%=60'000'000;
    result.bytes[5]=':';write_two(rem/1'000'000,6);rem%=1'000'000;
    result.length=8;
    if(rem) {
            result.bytes[8]='.';
            auto const begin=result.bytes.data()+9;
            auto const converted=std::to_chars(begin,begin+6,rem);
            auto const digits=static_cast<std::size_t>(converted.ptr-begin);
            std::ranges::copy_backward(std::span(begin,digits),result.bytes.begin()+15);
            std::ranges::fill(std::span(begin,6-digits),'0');
            result.length=15;
            while(result.bytes[result.length-1]=='0')--result.length;
    }
    return result;
}
constexpr time_value round_time(time_value value,unsigned precision) {
    std::int64_t scale=1;
    for(unsigned i=precision;i<6;++i)scale*=10;
    return {((value.microseconds+scale/2)/scale)*scale};
}
}
