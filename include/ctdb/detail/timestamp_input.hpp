#pragma once
#include <ctdb/timestamp.hpp>
#include <ctdb/detail/date_input.hpp>
#include <ctdb/detail/time_input.hpp>

namespace ctdb::detail {
constexpr std::expected<timestamp_value,error> timestamp_input(std::string_view input,unsigned precision=6) {
    input=trim_input(input);
    if(ascii_iequal(input,"infinity") || ascii_iequal(input,"+infinity"))return timestamp_value::infinity();
    if(ascii_iequal(input,"-infinity"))return timestamp_value::infinity(true);
    if(input=="epoch")return timestamp_value{-10'957*microseconds_per_day};
    bool bc=false;
    if(input.ends_with(" BC")) {bc=true;input.remove_suffix(3);}
    else if(input.ends_with(" AD"))input.remove_suffix(3);
    auto const separator=input.find_first_of(" T");
    auto const date_part=input.substr(0,separator);
    if(date_part.size()>16)return std::unexpected(error::invalid_datetime_format);
    std::array<char,20> date_bytes{};
    std::ranges::copy(date_part,date_bytes.begin());
    auto date_length=date_part.size();
    if(bc) {date_bytes[date_length++]=' ';date_bytes[date_length++]='B';date_bytes[date_length++]='C';}
    auto const date=date_input(std::string_view(date_bytes.data(),date_length));
    if(!date)return std::unexpected(date.error());
    time_value clock{};
    if(separator!=input.npos) {
        auto const remainder=input.substr(separator+1);
        if(remainder.empty())return std::unexpected(error::invalid_datetime_format);
        auto const parsed=time_input(remainder,6);
        if(!parsed)return std::unexpected(parsed.error());
        clock=*parsed;
    }
    auto const days=static_cast<std::int64_t>(date->days)+(clock.microseconds==microseconds_per_day);
    if(days<date_days(-4713,11,24) || days>date_days(294276,12,31))
        return std::unexpected(error::datetime_overflow);
    auto const value=timestamp_value{days*microseconds_per_day+clock.microseconds%microseconds_per_day};
    if(!valid_timestamp(value))return std::unexpected(error::datetime_overflow);
    auto const rounded=round_timestamp(value,precision);
    if(!valid_timestamp(rounded))return std::unexpected(error::datetime_overflow);
    return rounded;
}
}
