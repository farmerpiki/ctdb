#pragma once
#include <ctdb/detail/text_input.hpp>
#include <ctdb/decimal.hpp>
namespace ctdb::detail {
enum class lsn_operation {add,subtract};
template<lsn_operation Operation,class A,class B>constexpr auto lsn_arithmetic(A const& a,B const& b) {
    if constexpr(std::same_as<A,pg_lsn_value> && std::same_as<B,pg_lsn_value>) {
        static_assert(Operation==lsn_operation::subtract);
        return std::expected<decimal_value,error>(decimal_value::from_scaled(static_cast<__int128_t>(a.value)-static_cast<__int128_t>(b.value),0));
    } else if constexpr(std::same_as<A,pg_lsn_value>) {
        auto calculate=[&]()->std::expected<pg_lsn_value,error> {
            if(!b.finite())return std::unexpected(error::unsupported_value);
            auto const start=decimal_value::from_scaled(static_cast<__int128_t>(a.value),0);
            decimal_value result;
            bool const valid=Operation==lsn_operation::add?decimal_value::add(start,b,result):decimal_value::subtract(start,b,result);
            if(!valid)return std::unexpected(error::invalid_parameter);
            auto const rounded=result.template rounded<__int128_t>();
            if(!rounded || *rounded<0 || *rounded>static_cast<__int128_t>(std::numeric_limits<std::uint64_t>::max()))return std::unexpected(error::invalid_parameter);
            return pg_lsn_value{static_cast<std::uint64_t>(*rounded)};
        };
        return calculate();
    } else {
        static_assert(Operation==lsn_operation::add);
        return lsn_arithmetic<Operation>(b,a);
    }
}
}
