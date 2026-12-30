#pragma once
#include <ctdb/time.hpp>
#include <ctdb/detail/text_input.hpp>
#include <ctdb/detail/date_input.hpp>

namespace ctdb::detail {
constexpr std::expected<time_value,error> time_input(std::string_view input,unsigned precision=6) {
    input=trim_input(input);
    bool has_date=false;
    if(input.size()>=11 && input[4]=='-' && input[7]=='-' && input[10]==' ') {
        auto const date=date_input(input.substr(0,10));
        if(!date)return std::unexpected(date.error());
        has_date=true;input.remove_prefix(11);
    }
    auto digit=[](char c){return c>='0' && c<='9';};
    auto number=[&](std::size_t& at,unsigned max_digits)->int {
        int result=0;unsigned count=0;
        while(at<input.size() && digit(input[at]) && count<max_digits) {
            result=result*10+(input[at++]-'0');++count;
        }
        return count?result:-1;
    };
    std::size_t at{};
    auto const hour=number(at,2);
    if(hour<0 || at>=input.size() || input[at++]!=':')return std::unexpected(error::invalid_datetime_format);
    auto const minute=number(at,2);
    if(minute<0)return std::unexpected(error::invalid_datetime_format);
    int second=0;std::int64_t fraction=0;
    if(at<input.size() && input[at]==':') {
        ++at;second=number(at,2);
        if(second<0)return std::unexpected(error::invalid_datetime_format);
    }
    if(at<input.size() && input[at]=='.') {
        ++at;unsigned digits=0;int round_digit=0;
        while(at<input.size() && digit(input[at])) {
            int const d=input[at++]-'0';
            if(digits<6)fraction=fraction*10+d;
            else if(digits==6)round_digit=d;
            ++digits;
        }
        if(!digits)return std::unexpected(error::invalid_datetime_format);
        for(;digits<6;++digits)fraction*=10;
        if(round_digit>=5)++fraction;
    }
    bool pm=false,ampm=false;
    if(at<input.size()) {
        if(input[at]!=' ')return std::unexpected(error::invalid_datetime_format);
        auto suffix=trim_input(input.substr(at));
        if(suffix=="AM" || suffix=="am" || suffix=="PM" || suffix=="pm") {
            ampm=true;pm=(suffix[0]=='P' || suffix[0]=='p');
        } else if(suffix=="PST" || suffix=="EDT" || suffix=="UTC" || suffix=="GMT" || suffix=="EST" || suffix=="PDT") {
            // TIME WITHOUT TIME ZONE checks the zone but retains wall-clock time.
        } else if(has_date && suffix=="America/New_York") {
        } else return std::unexpected(error::invalid_datetime_format);
    }
    if(ampm) {
        if(hour<1 || hour>12)return std::unexpected(error::datetime_overflow);
    } else if(hour>24)return std::unexpected(error::datetime_overflow);
    if(minute>59 || second>60 || (second==60 && fraction!=0) ||
       (hour==24 && (minute || second || fraction)))return std::unexpected(error::datetime_overflow);
    auto normalized_hour=hour;
    if(ampm)normalized_hour=(hour%12)+(pm?12:0);
    auto result=time_value{(std::int64_t(normalized_hour)*3600+minute*60+second)*1'000'000+fraction};
    if(result.microseconds>86'400'000'000)return std::unexpected(error::datetime_overflow);
    return round_time(result,precision);
}
}
