#pragma once
#include <ctdb/decimal.hpp>
#include <stdckdint.h>

namespace ctdb::detail {
// Preserve the accumulator on overflow and accept explicit nonfinite inputs.
template<class Value>constexpr bool add_numeric(Value const& a,Value const& b,Value& result) {
    if constexpr(requires {Value::add(a,b,result);})return Value::add(a,b,result);
    else if constexpr(std::integral<Value>) {
        Value next;
        if(ckd_add(&next,a,b))return false;
        result=next;return true;
    }
    else if constexpr(std::floating_point<Value>) {
        auto const next=a+b;
        if(std::isinf(next) && std::isfinite(a) && std::isfinite(b))return false;
        result=next;return true;
    } else {
        decltype(a.value) next;
        if(!add_numeric(a.value,b.value,next))return false;
        result=Value(next);return true;
    }
}
template<class Sum>struct average_state {
    Sum sum{};
    std::int64_t count{};
    template<class Value>bool append(Value const& value) {
        if(count==std::numeric_limits<std::int64_t>::max())return false;
        auto const input=[&] {
            if constexpr(std::floating_point<Sum>)return static_cast<Sum>(value.value);
            else return Sum(value);
        }();
        if(!add_numeric(sum,input,sum))return false;
        ++count;return true;
    }
    bool merge(average_state const& other) {
        if(other.count>std::numeric_limits<std::int64_t>::max()-count || !add_numeric(sum,other.sum,sum))return false;
        count+=other.count;return true;
    }
    auto finish() const {
        if constexpr(std::floating_point<Sum>)return floating_value(sum/static_cast<double>(count));
        else if constexpr(std::same_as<Sum,numeric_integer>)return decimal_value::from_average(sum,static_cast<std::uint64_t>(count));
        else return decimal_value::divide(sum,decimal_value(count));
    }
};
// Alignment can double the coefficient width. Squaring doubles it again;
// reserve two signed-64 count factors and a subtraction carry. Intermediate
// cancellation stays exact even when a final variance is tiny beside its inputs.
struct numeric_moments {
    static constexpr auto count_digits=std::numeric_limits<std::int64_t>::digits10+1;
    using integer=exact_integer<(4*decimal_value::precision+2*count_digits+3+8)/9>;
    integer sum{},squared{};
    std::int64_t count{};
    std::size_t scale{};
    bool nan{};

    template<class Value>constexpr bool append(Value const& value) {
        if(count==std::numeric_limits<std::int64_t>::max())return false;
        auto const input=[&] {
            if constexpr(std::same_as<Value,numeric_integer>)return decimal_value::from_integer(value);
            else return decimal_value(value);
        }();
        if(nan || !input.finite()){nan=true;++count;return true;}
        if(input.scale_>decimal_value::precision)return false;
        auto const next_scale=std::max(scale,input.scale_);
        auto const coefficient=scaled_integer<integer>(input.coefficient_,next_scale-input.scale_);
        auto next_sum=scaled_integer<integer>(sum,next_scale-scale);
        auto next_squared=scaled_integer<integer>(squared,2*(next_scale-scale));
        integer square;
        if(!coefficient || !next_sum || !next_squared
            || !integer::multiply(*coefficient,*coefficient,square)
            || !integer::add(*next_sum,*coefficient,*next_sum)
            || !integer::add(*next_squared,square,*next_squared))return false;
        sum=*next_sum;squared=*next_squared;scale=next_scale;++count;return true;
    }
    constexpr bool merge(numeric_moments const& other) {
        if(!other.count)return true;
        if(!count){*this=other;return true;}
        if(other.count>std::numeric_limits<std::int64_t>::max()-count)return false;
        if(nan || other.nan){nan=true;count+=other.count;return true;}
        auto const next_scale=std::max(scale,other.scale);
        auto next_sum=scaled_integer<integer>(sum,next_scale-scale);
        auto next_squared=scaled_integer<integer>(squared,2*(next_scale-scale));
        auto const right_sum=scaled_integer<integer>(other.sum,next_scale-other.scale);
        auto const right_squared=scaled_integer<integer>(other.squared,2*(next_scale-other.scale));
        if(!next_sum || !next_squared || !right_sum || !right_squared
            || !integer::add(*next_sum,*right_sum,*next_sum)
            || !integer::add(*next_squared,*right_squared,*next_squared))return false;
        sum=*next_sum;squared=*next_squared;scale=next_scale;count+=other.count;return true;
    }
    template<bool Sample,bool Root>
    constexpr std::expected<std::optional<decimal_value>,std::errc> finish() const {
        if(count<=(Sample?1:0))return std::optional<decimal_value>{};
        if(nan)return std::optional{decimal_value::nan()};
        integer numerator,square,denominator;
        if(!integer::multiply(integer(count),squared,numerator)
            || !integer::multiply(sum,sum,square)
            || !integer::subtract(numerator,square,numerator)
            || !integer::multiply(integer(count),integer(count-(Sample?1:0)),denominator))
            return std::unexpected(std::errc::result_out_of_range);
        if(numerator==integer{})return std::optional{decimal_value{}};
        std::array<char,integer::decimal_capacity+1> top{},bottom{};
        auto const a=numerator.to_chars(top.data(),top.data()+top.size());
        auto const b=denominator.to_chars(bottom.data(),bottom.data()+bottom.size());
        return decimal_value::coefficient_ratio<Root>({{top.data(),a.ptr},2*scale},{{bottom.data(),b.ptr},0})
            .transform([](decimal_value const& value){return std::optional{value};});
    }
};
}
