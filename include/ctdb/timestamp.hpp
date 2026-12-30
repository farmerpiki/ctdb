#pragma once
#include <ctdb/date.hpp>
#include <ctdb/time.hpp>
#include <algorithm>
#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>

namespace ctdb {
inline constexpr std::int64_t microseconds_per_day=86'400'000'000;
struct timestamp_value {
    std::int64_t microseconds{};
    static constexpr timestamp_value infinity(bool negative=false) {return {negative?std::numeric_limits<std::int64_t>::min():std::numeric_limits<std::int64_t>::max()};}
    constexpr bool finite() const {return microseconds!=infinity().microseconds && microseconds!=infinity(true).microseconds;}
    constexpr auto operator<=>(timestamp_value const&) const = default;
};
struct zoned_timestamp_value {
    timestamp_value utc{};
    constexpr auto operator<=>(zoned_timestamp_value const&) const = default;
};
constexpr std::int64_t timestamp_minimum=date_days(-4713,11,24)*microseconds_per_day;
constexpr std::int64_t timestamp_maximum=date_days(294276,12,31)*microseconds_per_day+microseconds_per_day-1;
constexpr bool valid_timestamp(timestamp_value value) {
    return !value.finite() || (value.microseconds>=timestamp_minimum && value.microseconds<=timestamp_maximum);
}
constexpr bool valid_timestamp(zoned_timestamp_value value) {return valid_timestamp(value.utc);}
constexpr std::int64_t timestamp_day(timestamp_value value) {
    auto const quotient=value.microseconds/microseconds_per_day;
    return quotient-(value.microseconds%microseconds_per_day<0);
}
constexpr time_value timestamp_time(timestamp_value value) {
    return {value.microseconds-timestamp_day(value)*microseconds_per_day};
}
constexpr std::pair<__int128_t,unsigned> timestamp_julian_parts(timestamp_value value) {
    auto remainder=timestamp_time(value).microseconds;
    // PostgreSQL's NUMERIC division selects at least 16 significant digits in
    // base 10,000. With the fixed day denominator this yields 20/24/28 places.
    auto const scale=remainder>=100'000'000?20U:remainder>=10'000?24U:28U;
    __int128_t factor=1, fraction=0;
    for(unsigned digit=0;digit<scale;++digit) {
        factor*=10;
        remainder*=10;
        fraction=fraction*10+remainder/microseconds_per_day;
        remainder%=microseconds_per_day;
    }
    if(remainder*2>=microseconds_per_day)++fraction;
    auto const julian=date_field(date_value{static_cast<std::int32_t>(timestamp_day(value))},19);
    return {static_cast<__int128_t>(julian)*factor+fraction,scale};
}
constexpr timestamp_value round_timestamp(timestamp_value value,unsigned precision) {
    if(!value.finite() || precision>=6)return value;
    std::int64_t scale=1;
    for(unsigned i=precision;i<6;++i)scale*=10;
    // PostgreSQL rounds ties away from its 2000 epoch, including negative ties.
    // Work on the signed value without adding an offset to the original input.
    // Valid timestamps have enough int64 headroom for the rounded result;
    // callers still check whether it lies within the supported timestamp range.
    auto quotient=value.microseconds/scale;
    auto const remainder=value.microseconds%scale;
    if(remainder>=scale/2)++quotient;
    else if(remainder<=-scale/2)--quotient;
    return {quotient*scale};
}
constexpr std::optional<timestamp_value> truncate_timestamp(timestamp_value value,unsigned field) {
    if(!value.finite())return value;
    auto day=timestamp_day(value);
    auto const civil=date_civil(static_cast<std::int32_t>(day));
    auto year=civil.year;
    auto month=civil.month;
    auto clock=timestamp_time(value).microseconds;
    if(field<=8) {
        if(field==1)year=((year-1)-((year-1)%1000+1000)%1000)+1;
        else if(field==2)year=((year-1)-((year-1)%100+100)%100)+1;
        else if(field==3)year=year-((year%10+10)%10);
        if(field<=4)month=1;
        else if(field==5)month=1+3*((month-1)/3);
        day=date_days(year,month,field>=7?civil.day:1);
        if(field==7) {
            auto const isodow=static_cast<std::int64_t>((day%7+12)%7+1);
            day-=isodow-1;
        }
        clock=0;
    } else {
        auto const scale=field==9?3'600'000'000LL:field==10?60'000'000LL:field==11?1'000'000LL:field==12?1'000LL:1LL;
        clock-=clock%scale;
    }
    auto const result=timestamp_value{day*microseconds_per_day+clock};
    if(!valid_timestamp(result))return std::nullopt;
    return result;
}
struct timestamp_text {
    std::array<char,48> bytes{};
    std::uint8_t length{};
    constexpr std::string_view view() const {return {bytes.data(),length};}
};
constexpr timestamp_text format_timestamp(timestamp_value value) {
    timestamp_text result;
    if(!value.finite()) {
        auto const spelling=value.microseconds<0?std::string_view("-infinity"):std::string_view("infinity");
        result.length=static_cast<std::uint8_t>(spelling.size());std::ranges::copy(spelling,result.bytes.begin());return result;
    }
    auto const day=timestamp_day(value);
    auto const date=format_date(date_value{static_cast<std::int32_t>(day)});
    auto const clock=format_time(timestamp_time(value));
    auto const era=date.view().ends_with(" BC")?std::size_t{3}:std::size_t{};
    auto const date_length=date.length-era;
    std::ranges::copy(date.view().substr(0,date_length),result.bytes.begin());
    result.bytes[date_length]=' ';
    std::ranges::copy(clock.view(),result.bytes.begin()+date_length+1);
    result.length=static_cast<std::uint8_t>(date_length+1+clock.length);
    if(era) {
        result.bytes[result.length++]=' ';
        result.bytes[result.length++]='B';
        result.bytes[result.length++]='C';
    }
    return result;
}
constexpr timestamp_text format_timestamp(zoned_timestamp_value value) {
    auto result=format_timestamp(value.utc);
    if(!value.utc.finite())return result;
    // ISO timestamp places the era after the UTC offset.
    auto const bc=result.view().ends_with(" BC");
    if(bc)result.length-=3;
    for(auto c:std::string_view("+00"))result.bytes[result.length++]=c;
    if(bc)for(auto c:std::string_view(" BC"))result.bytes[result.length++]=c;
    return result;
}
}
