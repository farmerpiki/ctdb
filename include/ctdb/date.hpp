#pragma once
#include <array>
#include <algorithm>
#include <charconv>
#include <compare>
#include <cstdint>
#include <optional>
#include <limits>
#include <ranges>
#include <chrono>
#include <string_view>

namespace ctdb {
// Signed Gregorian days since 2000-01-01, matching PostgreSQL's finite
// DATE range while remaining a four-byte, trivially copyable stored scalar.
struct date_value {
    std::int32_t days{};
    static constexpr date_value infinity(bool negative=false) {return {negative?std::numeric_limits<std::int32_t>::min():std::numeric_limits<std::int32_t>::max()};}
    constexpr bool finite() const {return days!=infinity().days && days!=infinity(true).days;}
    constexpr auto operator<=>(date_value const&) const = default;
};
enum class date_order {mdy,dmy,ymd};
inline date_value current_date_utc() {
    auto const unix_days=std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()).time_since_epoch().count();
    return {static_cast<std::int32_t>(unix_days-10957)};
}
struct civil_date {std::int64_t year;unsigned month,day;};
constexpr std::int64_t date_days(std::int64_t year,unsigned month,unsigned day) {
    year-=month<=2;
    auto const era=(year>=0?year:year-399)/400;
    auto const year_of_era=static_cast<unsigned>(year-era*400);
    auto const day_of_year=(153*(month>2?month-3:month+9)+2)/5+day-1;
    auto const year_of_era_day=year_of_era*365+year_of_era/4-year_of_era/100+day_of_year;
    return era*146097+static_cast<std::int64_t>(year_of_era_day)-730425;
}
constexpr civil_date date_civil(std::int32_t days) {
    auto const z=static_cast<std::int64_t>(days)+730425;
    auto const era=(z>=0?z:z-146096)/146097;
    auto const day_of_era=static_cast<unsigned>(z-era*146097);
    auto const year_of_era=(day_of_era-day_of_era/1460+day_of_era/36524-day_of_era/146096)/365;
    auto year=static_cast<std::int64_t>(year_of_era)+era*400;
    auto const day_of_year=day_of_era-(365*year_of_era+year_of_era/4-year_of_era/100);
    auto const month_part=(5*day_of_year+2)/153;
    auto const day=day_of_year-(153*month_part+2)/5+1;
    auto const month=month_part<10?month_part+3:month_part-9;
    year+=month<=2;
    return {year,month,day};
}
constexpr bool valid_date(date_value value) {
    return !value.finite() || (value.days>=date_days(-4713,11,24) && value.days<=date_days(5874897,12,31));
}
constexpr std::optional<date_value> make_date(std::int32_t year,std::int32_t month,std::int32_t day) {
    if(year==0 || month<1 || month>12 || day<1 || day>31)
        return std::nullopt;
    auto const astronomical=static_cast<std::int64_t>(year)+(year<0);
    auto const days=date_days(astronomical,static_cast<unsigned>(month),static_cast<unsigned>(day));
    if(days<date_days(-4713,11,24) || days>date_days(5874897,12,31))
        return std::nullopt;
    auto const result=date_value{static_cast<std::int32_t>(days)};
    auto const civil=date_civil(result.days);
    if(civil.year!=astronomical || civil.month!=static_cast<unsigned>(month) || civil.day!=static_cast<unsigned>(day))
        return std::nullopt;
    return result;
}
constexpr std::int64_t date_field(date_value value,unsigned field) {
    auto const civil=date_civil(value.days);
    auto const year=civil.year>0?civil.year:civil.year-1;
    auto const weekday=[](std::int64_t days) {return static_cast<unsigned>((days%7+12)%7+1);}; // Monday=1
    switch(field) {
    case 6:return (static_cast<std::int64_t>(value.days)+10957)*86400; // Unix epoch seconds
    case 7:return year;
    case 8:return civil.month;
    case 9:return civil.day;
    case 10:return (civil.month-1)/3+1;
    case 11:return year>0?year/10:(year-8)/10;
    case 12:return year>0?(year-1)/100+1:-((-year-1)/100+1);
    case 13:return year>0?(year-1)/1000+1:-((-year-1)/1000+1);
    case 14:case 15: {
        auto const thursday=static_cast<std::int32_t>(value.days+4-static_cast<int>(weekday(value.days)));
        auto const iso_year=date_civil(thursday).year;
        if(field==14)return iso_year>0?iso_year:iso_year-1;
        auto const first_week=date_days(iso_year,1,4);
        auto const first_monday=first_week+1-static_cast<int>(weekday(first_week));
        return (static_cast<std::int64_t>(value.days)-first_monday)/7+1;
    }
    case 16:return weekday(value.days)%7; // Sunday=0
    case 17:return weekday(value.days);
    case 18:return static_cast<std::int64_t>(value.days)-date_days(civil.year,1,1)+1;
    case 19:return static_cast<std::int64_t>(value.days)+2451545;
    default:return 0;
    }
}
struct date_text {
    std::array<char,32> bytes{};
    std::uint8_t length{};
    constexpr std::string_view view() const {return {bytes.data(),length};}
};
constexpr date_text format_date(date_value value) {
    date_text result;
    if(!value.finite()) {
        auto const spelling=value.days<0?std::string_view("-infinity"):std::string_view("infinity");
        result.length=static_cast<std::uint8_t>(spelling.size());
        std::ranges::copy(spelling,result.bytes.begin());return result;
    }
    auto const civil=date_civil(value.days);
    auto const bc=civil.year<=0;
    auto const year=bc?1-civil.year:civil.year;
    auto const digits=std::to_chars(result.bytes.data(),result.bytes.data()+7,year);
    auto const count=static_cast<std::size_t>(digits.ptr-result.bytes.data());
    auto const width=std::max(count,std::size_t{4});
    for(std::size_t i=count;i>0;--i)result.bytes[width-count+i-1]=result.bytes[i-1];
    for(std::size_t i=0;i<width-count;++i)result.bytes[i]='0';
    auto write_two=[&](unsigned part,std::size_t at) {
        auto const converted=std::to_chars(result.bytes.data()+at,result.bytes.data()+at+2,part);
        if(converted.ptr==result.bytes.data()+at+1) {result.bytes[at+1]=result.bytes[at];result.bytes[at]='0';}
    };
    result.bytes[width]='-';write_two(civil.month,width+1);
    result.bytes[width+3]='-';write_two(civil.day,width+4);
    result.length=static_cast<std::uint8_t>(width+6);
    if(bc) {
        result.bytes[result.length++]=' ';
        result.bytes[result.length++]='B';result.bytes[result.length++]='C';
    }
    return result;
}
}
