#pragma once
#include <ctdb/detail/sql_scalar_kind.hpp>
#include <ctdb/timestamp.hpp>
namespace ctdb::sql::detail {
template<extraction_field Field,bool Floating,class Result,class Value>
Result extract_temporal(Value input) {
    if constexpr(std::same_as<Value,date_value> || std::same_as<Value,timestamp_value>) {
        if(!input.finite()) {
            if constexpr(!monotonic_extraction(Field))return Result{};
            else {
                auto const negative=[](auto value){if constexpr(std::same_as<Value,date_value>)return value.days<0;else return value.microseconds<0;}(input);
                if constexpr(Floating)return Result(floating_value(negative?-std::numeric_limits<double>::infinity():std::numeric_limits<double>::infinity()));
                else return Result(decimal_value::infinity(negative));
            }
        }
    }
    __int128_t coefficient{};unsigned scale{};
    if constexpr(std::same_as<std::remove_cvref_t<decltype(input)>,ctdb::date_value>) {
        auto const date=input;
        coefficient=ctdb::date_field(date,std::to_underlying(Field));
    }
    else {
        constexpr bool timestamp=std::same_as<std::remove_cvref_t<decltype(input)>,ctdb::timestamp_value>;
        auto const value=input;
        auto const us=[&] {
            if constexpr(timestamp)return ctdb::timestamp_time(value).microseconds;
            else return value.microseconds;
        }();
        if constexpr(Field==extraction_field::microsecond)coefficient=us%60'000'000;
        else if constexpr(Field==extraction_field::millisecond) {coefficient=us%60'000'000;scale=3;}
        else if constexpr(Field==extraction_field::second) {coefficient=us%60'000'000;scale=6;}
        else if constexpr(Field==extraction_field::minute)coefficient=(us/60'000'000)%60;
        else if constexpr(Field==extraction_field::hour)coefficient=us/3'600'000'000;
        else if constexpr(timestamp) {
            auto const day=ctdb::timestamp_day(value);
            if constexpr(Field==extraction_field::epoch) {
                coefficient=(static_cast<__int128_t>(day)+10957)*ctdb::microseconds_per_day+us;
                scale=6;
            } else if constexpr(Field==extraction_field::julian) {
                auto const julian=ctdb::date_field(ctdb::date_value{static_cast<std::int32_t>(day)},19);
                if constexpr(Floating)
                    return Result(ctdb::floating_value(static_cast<double>(julian)+static_cast<double>(us)/ctdb::microseconds_per_day));
                else {
                    auto const parts=ctdb::timestamp_julian_parts(value);
                    coefficient=parts.first;scale=parts.second;
                }
            } else coefficient=ctdb::date_field(ctdb::date_value{static_cast<std::int32_t>(day)},std::to_underlying(Field));
        } else {coefficient=us;scale=6;}
    }
    if constexpr(!Floating)return Result(ctdb::decimal_value::from_scaled(coefficient,scale));
    else {
        double const value=static_cast<double>(coefficient)/(scale==3?1'000.0:scale==6?1'000'000.0:1.0);
        return Result(ctdb::floating_value(value));
    }
}
}
