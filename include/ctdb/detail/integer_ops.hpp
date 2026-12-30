#pragma once
#include <ctdb/ctdb.hpp>
#include <bit>
#include <limits>
#include <numeric>
#include <stdckdint.h>
#include <type_traits>

namespace ctdb::detail {
enum class integer_operation { bit_and,bit_or,bit_xor,bit_not,shift_left,shift_right,gcd,lcm };
constexpr bool integer_shift(integer_operation op) {return op==integer_operation::shift_left || op==integer_operation::shift_right;}
constexpr bool integer_math(integer_operation op) {return op==integer_operation::gcd || op==integer_operation::lcm;}
constexpr bool integer_unary(integer_operation op) {return op==integer_operation::bit_not;}
template<integer_operation Op,std::signed_integral T,std::integral U=T>
constexpr std::expected<T,error> integer_value(T a,U b={}) {
    using Unsigned=std::make_unsigned_t<T>;
    if constexpr(integer_math(Op)) {
        // std::gcd on signed minima violates its representability precondition.
        // Unsigned magnitudes handle those inputs without negating a signed min.
        auto magnitude=[](T value) {auto const bits=static_cast<Unsigned>(value);return value<0?static_cast<Unsigned>(Unsigned(0)-bits):bits;};
        auto const x=magnitude(a),y=magnitude(static_cast<T>(b));
        auto result=std::gcd(x,y);
        if constexpr(Op==integer_operation::lcm) {
            if(!x || !y)return T{0};
            if(ckd_mul(&result,x/result,y))return std::unexpected(error::numeric_overflow);
        }
        if(result>static_cast<Unsigned>(std::numeric_limits<T>::max()))return std::unexpected(error::numeric_overflow);
        return static_cast<T>(result);
    } else if constexpr(integer_shift(Op)) {
        // PostgreSQL promotes SMALLINT to int32 in its shift implementations.
        using Promoted=std::conditional_t<(sizeof(T)<sizeof(std::int32_t)),std::int32_t,T>;
        using Bits=std::make_unsigned_t<Promoted>;
        if(b<0 || b>=std::numeric_limits<Bits>::digits)return std::unexpected(error::invalid_parameter);
        if constexpr(Op==integer_operation::shift_right)return static_cast<T>(static_cast<Promoted>(a)>>b);
        else {
            auto const bits=static_cast<Bits>(static_cast<Promoted>(a))<<b;
            return std::bit_cast<T>(static_cast<Unsigned>(bits));
        }
    } else {
        auto const x=static_cast<Unsigned>(a),y=static_cast<Unsigned>(b);
        auto const bits=[&] {
            if constexpr(Op==integer_operation::bit_and)return x&y;
            else if constexpr(Op==integer_operation::bit_or)return x|y;
            else if constexpr(Op==integer_operation::bit_xor)return x^y;
            else return ~x;
        }();
        return std::bit_cast<T>(static_cast<Unsigned>(bits));
    }
}
}
