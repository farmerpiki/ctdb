#pragma once
#include <ctdb/ctdb.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <expected>
#include <limits>
#include <numbers>
#include <string_view>

namespace ctdb::detail {
enum class float_operation {power,exp,ln,sinh,cosh,tanh,asinh,acosh,atanh,erf,erfc,gamma,lgamma,sind,cosd,tand,cotd,asind,acosd,atand,atan2d};
struct float_function {std::string_view name;float_operation operation;bool binary=false;};
inline constexpr std::array float_functions{
    float_function{"power",float_operation::power,true},
    float_function{"exp",float_operation::exp},float_function{"ln",float_operation::ln},
    float_function{"sinh",float_operation::sinh},float_function{"cosh",float_operation::cosh},float_function{"tanh",float_operation::tanh},
    float_function{"asinh",float_operation::asinh},float_function{"acosh",float_operation::acosh},float_function{"atanh",float_operation::atanh},
    float_function{"erf",float_operation::erf},float_function{"erfc",float_operation::erfc},
    float_function{"gamma",float_operation::gamma},float_function{"lgamma",float_operation::lgamma},
    float_function{"sind",float_operation::sind},float_function{"cosd",float_operation::cosd},
    float_function{"tand",float_operation::tand},float_function{"cotd",float_operation::cotd},
    float_function{"asind",float_operation::asind},float_function{"acosd",float_operation::acosd},
    float_function{"atand",float_operation::atand},float_function{"atan2d",float_operation::atan2d,true}};
// Degree functions reduce first, and preserve the exact special angles promised
// by PostgreSQL. General angles use the standard library's libm implementation.
inline double sine_degrees(double x) {
    x=std::fmod(x,360.0);
    double sign=1;
    if(std::signbit(x)){x=-x;sign=-1;}
    if(x>180){x-=180;sign=-sign;}
    if(x>90)x=180-x;
    if(x==0)return sign*x;
    if(x==30)return sign*.5;
    if(x==90)return sign;
    return sign*std::sin(x*(std::numbers::pi/180));
}
// Keep libm calls at runtime: GCC folds some constexpr library functions with
// different final rounding than the platform routine used by PostgreSQL.
template<float_operation Operation> [[gnu::noinline,gnu::noclone]]
inline std::expected<double,error> float_math(double x,double y=0) {
    constexpr auto op=Operation;
    double result{};
    if constexpr(op==float_operation::power) {
        if(std::isnan(x))return y==0?1:std::numeric_limits<double>::quiet_NaN();
        if(std::isnan(y))return x==1?1:std::numeric_limits<double>::quiet_NaN();
        if((x==0 && y<0) || (x<0 && std::floor(y)!=y))return std::unexpected(error::invalid_power_argument);
        result=std::pow(x,y);
        if(std::isfinite(x) && std::isfinite(y) && (std::isinf(result) || (result==0 && x!=0)))return std::unexpected(error::numeric_overflow);
    } else if constexpr(op==float_operation::exp) {
        result=std::exp(x);
        if(std::isfinite(x) && (std::isinf(result) || result==0))return std::unexpected(error::numeric_overflow);
    } else if constexpr(op==float_operation::ln) {
        if(x<=0)return std::unexpected(error::invalid_log_argument);
        result=std::log(x);
    } else if constexpr(op==float_operation::sinh)result=std::sinh(x);
    else if constexpr(op==float_operation::cosh)result=std::cosh(x);
    else if constexpr(op==float_operation::tanh)result=std::tanh(x);
    else if constexpr(op==float_operation::asinh)result=std::asinh(x);
    else if constexpr(op==float_operation::acosh) {
        if(x<1)return std::unexpected(error::numeric_overflow);
        result=std::acosh(x);
    } else if constexpr(op==float_operation::atanh) {
        if(x < -1 || x>1)return std::unexpected(error::numeric_overflow);
        result=std::atanh(x);
    } else if constexpr(op==float_operation::erf)result=std::erf(x);
    else if constexpr(op==float_operation::erfc)result=std::erfc(x);
    else if constexpr(op==float_operation::gamma) {
        if(x==-std::numeric_limits<double>::infinity() || (x<=0 && std::floor(x)==x))return std::unexpected(error::numeric_overflow);
        result=std::tgamma(x);
        if(std::isfinite(x) && (!std::isfinite(result) || result==0))return std::unexpected(error::numeric_overflow);
    } else if constexpr(op==float_operation::lgamma) {
        if(x<=0 && std::isfinite(x) && std::floor(x)==x)return std::unexpected(error::numeric_overflow);
        result=std::lgamma(x);
        if(std::isfinite(x) && std::isinf(result))return std::unexpected(error::numeric_overflow);
    } else if constexpr(op==float_operation::sind || op==float_operation::cosd || op==float_operation::tand || op==float_operation::cotd) {
        if(std::isinf(x))return std::unexpected(error::numeric_overflow);
        if(std::isnan(x))return x;
        auto const sine=sine_degrees(x),cosine=sine_degrees(std::fmod(x,360.0)+90);
        if constexpr(op==float_operation::sind)result=sine;
        if constexpr(op==float_operation::cosd)result=cosine;
        if constexpr(op==float_operation::tand)result=sine/cosine;
        if constexpr(op==float_operation::cotd)result=cosine/sine;
        // Equal magnitudes at odd multiples of 45 degrees give exact +/-1.
        if constexpr(op==float_operation::tand || op==float_operation::cotd) {
            auto angle=std::fmod(x,180.0);if(angle<0)angle+=180;
            if(angle==45)result=1;
            if(angle==135)result=-1;
            // PostgreSQL deliberately normalizes zero for tangent/cotangent.
            if(result==0)result=0;
        }
    } else if constexpr(op==float_operation::asind || op==float_operation::acosd) {
        if(x < -1 || x>1)return std::unexpected(error::numeric_overflow);
        if constexpr(op==float_operation::asind) {
            if(x==-1)result=-90;else if(x==-.5)result=-30;else if(x==0)result=0;else if(x==.5)result=30;else if(x==1)result=90;else result=std::asin(x)*(180/std::numbers::pi);
        } else {
            if(x==-1)result=180;else if(x==-.5)result=120;else if(x==0)result=90;else if(x==.5)result=60;else if(x==1)result=0;else result=std::acos(x)*(180/std::numbers::pi);
        }
    } else if constexpr(op==float_operation::atand)result=std::atan(x)*(180/std::numbers::pi);
    else if constexpr(op==float_operation::atan2d)result=std::atan2(x,y)*(180/std::numbers::pi);
    return result;
}
template<class Float>constexpr auto float_send(Float value) {
    static_assert(std::numeric_limits<Float>::is_iec559);
    auto bytes=std::bit_cast<std::array<char,sizeof(Float)>>(value);
    if constexpr(std::endian::native==std::endian::little)std::ranges::reverse(bytes);
    return bytes;
}
}
