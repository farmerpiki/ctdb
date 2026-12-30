#pragma once
#include <ctdb/ctdb.hpp>
#include <ctdb/decimal.hpp>
#include <ctdb/detail/text_ops.hpp>
#include <cmath>
#include <stdckdint.h>

namespace ctdb::detail {
enum class money_operation {add,subtract,multiply,divide};
inline std::expected<money_value,error> rounded_money(double cents) {
    auto const rounded=std::nearbyint(cents);
    // double cannot represent INT64_MAX: use an exclusive upper bound.
    if(!std::isfinite(rounded) || rounded>=0x1p63 || rounded < -0x1p63)return std::unexpected(error::numeric_overflow);
    return money_value{static_cast<std::int64_t>(rounded)};
}
template<money_operation Operation,class A,class B>
constexpr auto money_arithmetic(A const& a,B const& b) {
    constexpr bool both=std::same_as<A,money_value> && std::same_as<B,money_value>;
    using Result=std::conditional_t<both && Operation==money_operation::divide,floating_value,money_value>;
    auto calculate=[&]()->std::expected<Result,error> {
        if constexpr(both) {
            if constexpr(Operation==money_operation::divide) {
                if(b.cents==0)return std::unexpected(error::division_by_zero);
                return floating_value(static_cast<double>(a.cents)/static_cast<double>(b.cents));
            } else {
                std::int64_t cents{};bool overflow;
                if constexpr(Operation==money_operation::add)overflow=ckd_add(&cents,a.cents,b.cents);
                else overflow=ckd_sub(&cents,a.cents,b.cents);
                if(overflow)return std::unexpected(error::numeric_overflow);
                return money_value{cents};
            }
        } else if constexpr(std::same_as<A,money_value>) {
            if constexpr(std::signed_integral<B>) {
                std::int64_t cents{};
                if constexpr(Operation==money_operation::multiply) {
                    if(ckd_mul(&cents,a.cents,b))return std::unexpected(error::numeric_overflow);
                } else {
                    if(b==0)return std::unexpected(error::division_by_zero);
                    if(a.cents==std::numeric_limits<std::int64_t>::min() && b==-1)return std::unexpected(error::numeric_overflow);
                    cents=a.cents/b;
                }
                return money_value{cents};
            } else {
                if constexpr(Operation==money_operation::divide) {
                    if(b.value==0)return std::unexpected(error::division_by_zero);
                    return rounded_money(static_cast<double>(a.cents)/b.value);
                } else return rounded_money(static_cast<double>(a.cents)*b.value);
            }
        } else return money_arithmetic<Operation>(b,a);
    };
    return calculate();
}
constexpr auto money_words(money_value value) {
    text_builder<512> out;
    constexpr std::array<std::string_view,20> small{"zero","one","two","three","four","five","six","seven","eight","nine","ten","eleven","twelve","thirteen","fourteen","fifteen","sixteen","seventeen","eighteen","nineteen"};
    constexpr std::array<std::string_view,10> tens{"","","twenty","thirty","forty","fifty","sixty","seventy","eighty","ninety"};
    auto group=[&](unsigned n){
        if(n>=100){out.append(small[n/100]);out.append(" hundred");n%=100;if(n)out.append(" ");else return;}
        if(n>=20){out.append(tens[n/10]);n%=10;if(n)out.append(" ");else return;}
        out.append(small[n]);
    };
    if(value.cents<0)out.append("minus ");
    auto const magnitude=value.magnitude(),dollars=magnitude/100;
    constexpr std::array<std::string_view,6> powers{""," thousand "," million "," billion "," trillion "," quadrillion "};
    std::uint64_t divisor=1000000000000000ULL;
    for(std::size_t i=6;i-- >0;divisor/=1000) {
        auto const part=static_cast<unsigned>(dollars/divisor%1000);
        if(part){group(part);if(i)out.append(powers[i]);}
    }
    if(dollars==0)out.append("zero");
    out.append(dollars==1?" dollar and ":" dollars and ");group(magnitude%100);
    out.append(magnitude%100==1?" cent":" cents");
    // Every result has an ASCII first letter. Rebuild through the bounded owner.
    auto text=std::string_view(out.value);
    text_builder<512> capitalized;char const initial=static_cast<char>(text.front()-'a'+'A');
    capitalized.append(std::string_view(&initial,1));capitalized.append(text.substr(1));return capitalized.value;
}
}
