#pragma once
#ifndef CTDB_USE_MODULES
#include <cstdio>
#include <cstdlib>
#include <print>
#include <string>
#include <source_location>
#endif
#include <ctdb/query_api.hpp>
inline void require(auto const& value,std::source_location location=std::source_location::current()) { if(!bool(value)){std::println(stderr,"upstream fixture failed at {}:{}",location.file_name(),location.line());std::exit(2);} }
inline void string(std::string_view text) {
    std::putchar('"');
    for(unsigned char c:text) {
        if(c=='"'||c=='\\') {std::putchar('\\');std::putchar(c);}
        else if(c<32) std::print("\\u{:04x}",c);
        else std::putchar(c);
    }
    std::putchar('"');
}
inline int upstream_float_digits=1; // Test display contract, never an engine/session setting.
inline void scalar(auto const& value) {
    using T=std::remove_cvref_t<decltype(value)>;
    if constexpr(requires{value.has_value();}) {if(value)scalar(*value);else std::print("null");}
    else if constexpr(ctdb::detail::owned_text_type(^^T)) {using View=[:std::meta::template_arguments_of(std::meta::dealias(^^T))[1]:];scalar(View(value.raw()));}
    else if constexpr((std::same_as<T,ctdb::character_view> || std::same_as<T,ctdb::varchar_view>))string(value.raw());
    else if constexpr(std::same_as<T,ctdb::bytea_view>) {
        std::print("\"\\\\x");for(unsigned char byte:value.raw())std::print("{:02x}",byte);std::putchar('"');
    }
    else if constexpr(std::same_as<T,ctdb::internal_char>)string(ctdb::detail::internal_char_text(value).raw());
    else if constexpr(std::same_as<T,ctdb::time_value>)string(ctdb::format_time(value).view());
    else if constexpr(std::same_as<T,ctdb::date_value>)string(ctdb::format_date(value).view());
    else if constexpr(std::same_as<T,ctdb::timestamp_value> || std::same_as<T,ctdb::zoned_timestamp_value>)string(ctdb::format_timestamp(value).view());
    else if constexpr(std::same_as<T,ctdb::decimal_value> || std::same_as<T,ctdb::floating_value> || std::same_as<T,ctdb::real_value>) {
        std::array<char,ctdb::decimal_value::text_capacity> buffer;
        auto const converted=[&] {
            if constexpr(std::same_as<T,ctdb::floating_value> || std::same_as<T,ctdb::real_value>) {
                if(upstream_float_digits<=0 && std::isfinite(value.value))return std::to_chars(buffer.data(),buffer.data()+buffer.size(),value.value,std::chars_format::general,std::numeric_limits<decltype(value.value)>::digits10+upstream_float_digits);
            }
            return value.to_chars(buffer.data(),buffer.data()+buffer.size());
        }();require(converted.ec==std::errc{});
        string(std::string_view(buffer.data(),converted.ptr));
    }
    else if constexpr(ctdb::detail::fixed_scalar<T> || ctdb::detail::packed_bits<T>) {
        std::array<char,T::text_capacity> buffer;auto const converted=[&] {
            if constexpr(std::same_as<T,ctdb::floating_value> || std::same_as<T,ctdb::real_value>) {
                if(upstream_float_digits<=0 && std::isfinite(value.value))return std::to_chars(buffer.data(),buffer.data()+buffer.size(),value.value,std::chars_format::general,std::numeric_limits<decltype(value.value)>::digits10+upstream_float_digits);
            }
            return value.to_chars(buffer.data(),buffer.data()+buffer.size());
        }();require(converted.ec==std::errc{});string(std::string_view(buffer.data(),converted.ptr));
    }
    else if constexpr(ctdb::detail::bounded_array<T>) {
        auto const formatted=ctdb::detail::scalar_text_value<ctdb::detail::scalar_text_style::output>(value);require(formatted);string(std::string_view(*formatted));
    }
    else if constexpr(std::same_as<T,bool>)std::print("{}",value);
    else if constexpr(std::is_integral_v<T>)std::print("{}",static_cast<long long>(value));
    else string(value);
}
template<class Row> void emit(std::string_view key, Row const& row) {
    std::putchar('[');string(key);std::print(",[");bool first=true;
    template for (constexpr auto member:std::define_static_array(ctdb::detail::members<Row>())) {
        if(!first) std::putchar(',');
        first=false;
        std::putchar('[');string(ctdb::sql::column_name_of(member));std::putchar(',');scalar(row.[:member:]);std::putchar(']');
    }
    std::println("]]");
}

// Deliberately small semantic mapping: other errors must be reviewed before adoption.
inline std::string_view sqlstate(ctdb::error value) {
    switch(value) {
    case ctdb::error::foreign_key_violation:
    case ctdb::error::referenced_row: return "23503";
    case ctdb::error::duplicate_key: return "23505";
    case ctdb::error::cardinality_violation: return "21000";
    case ctdb::error::check_violation: return "23514";
    case ctdb::error::numeric_overflow: return "22003";
    case ctdb::error::division_by_zero: return "22012";
    case ctdb::error::text_too_long: return "22001";
    case ctdb::error::substring_error: return "22011";
    case ctdb::error::bit_length_mismatch:return "22026";
    case ctdb::error::invalid_bit_index:return "2202E";
    case ctdb::error::null_value_not_allowed: return "22004";
    case ctdb::error::unsupported_value: return "0A000";
    case ctdb::error::invalid_parameter: return "22023";
    case ctdb::error::invalid_pattern:return "22025";
    case ctdb::error::invalid_escape_usage:return "2200C";
    case ctdb::error::invalid_regular_expression:return "2201B";
    case ctdb::error::invalid_power_argument:return "2201F";
    case ctdb::error::invalid_log_argument:return "2201E";
    case ctdb::error::invalid_width_bucket_argument: return "2201G";
    case ctdb::error::invalid_text_representation: return "22P02";
    case ctdb::error::invalid_datetime_format: return "22007";
    case ctdb::error::datetime_overflow: return "22008";
    default: return "unmapped";
    }
}
inline void check_result(auto const& result, std::string_view expected, std::size_t emitted) {
    std::string_view actual="00000";
    if(!result) {
        require(emitted==0);
        if constexpr(requires {result.error().record;}) {
            require(!result.error().storage && result.error().record.has_value());
            actual=sqlstate(*result.error().record);
        } else actual=sqlstate(result.error());
    }
    if(actual!=expected) {
        std::println(stderr,"upstream SQLSTATE mismatch: got {}, expected {}",actual,expected);
        std::exit(2);
    }
}

consteval unsigned postgres_oid(std::meta::info type) {
    type=ctdb::detail::scalar_type(type);
    if(ctdb::detail::array_type(type)) {
        auto const element=postgres_oid(ctdb::detail::array_element(type));
        for(auto const [scalar,array]:std::array<std::pair<unsigned,unsigned>,14>{{{19,1003},{16,1000},{21,1005},{23,1007},{20,1016},{25,1009},{700,1021},{701,1022},{1700,1231},{1082,1182},{1083,1183},{1114,1115},{1042,1014},{1043,1015}}})if(element==scalar)return array;
        throw "upstream oracle: unmapped array element type";
    }
    if(ctdb::detail::bit_type(type))return ctdb::detail::bit_varying(type)?1562:1560;
    if(type==^^ctdb::name_view)return 19;
    if(type==^^ctdb::character_view)return 1042;
    if(type==^^ctdb::varchar_view)return 1043;
    if(type==^^ctdb::decimal_value)return 1700;
    if(type==^^ctdb::floating_value)return 701;
    if(type==^^ctdb::real_value)return 700;
    if(type==^^ctdb::oid_value)return 26;
    if(type==^^ctdb::pg_lsn_value)return 3220;
    if(type==^^ctdb::money_value)return 790;
    if(type==std::meta::dealias(^^ctdb::macaddr_value))return 829;
    if(type==std::meta::dealias(^^ctdb::macaddr8_value))return 774;
    if(type==^^bool)return 16;
    if(type==^^ctdb::internal_char)return 18;
    if(type==^^ctdb::time_value)return 1083;
    if(type==^^ctdb::date_value)return 1082;
    if(type==^^ctdb::timestamp_value)return 1114;
    if(type==^^ctdb::zoned_timestamp_value)return 1184;
    if(type==^^ctdb::bytea_view)return 17;
    if(type==std::meta::dealias(^^typename std::int16_t))return 21;
    if(type==std::meta::dealias(^^typename std::int32_t))return 23;
    if(type==std::meta::dealias(^^typename std::int64_t))return 20;
    if(ctdb::detail::owned_text_type(type))return postgres_oid(std::meta::template_arguments_of(type)[1]);
    if(type==std::meta::dealias(^^std::string_view))return 25;
    if(ctdb::sql::detail::numeric_type(type))return 1700;
    throw "upstream oracle: unmapped result type";
}
template<class Row>void emit_types(std::string_view key) {
    std::putchar('[');string(key);std::print(",[");bool first=true;
    template for (constexpr auto member:std::define_static_array(ctdb::detail::members<Row>())) {
        if(!first)std::putchar(',');
        first=false;
        std::putchar('[');string(ctdb::sql::column_name_of(member));
        std::print(",{}]",postgres_oid(std::meta::type_of(member)));
    }
    std::println("]]");
}
template<class Chain>consteval bool returns_rows() {
    if constexpr(requires {typename Chain::next;})return returns_rows<typename Chain::next>();
    else if constexpr(requires {Chain::part::ast;})return Chain::part::ast.has_returning;
    else return true;
}
template<class Operation>void emit_operation_types(std::string_view key) {
    constexpr bool returns=[] consteval {
        if constexpr(requires {typename Operation::pipeline;})return returns_rows<typename Operation::pipeline>();
        else return true;
    }();
    if constexpr(returns)emit_types<typename Operation::result_type>(key);
    else {std::putchar('[');string(key);std::println(",[]]");}
}

// Whole-script adaptation for nonunique index DDL: verify equality, ordering,
// duplicate retention and hash consistency over the current table contents.
// This does not assert that SQL execution uses a B-tree/hash access strategy.
template<std::meta::info Field,std::size_t Capacity>void verify_index_contract(auto const& table) {
    using Row=typename std::remove_cvref_t<decltype(table)>::row_type;
    using Value=std::remove_cvref_t<decltype(std::declval<Row>().[:Field:])>;
    std::array<Value,Capacity> values;std::size_t count{};
    table.for_each([&](auto const& row){require(count<Capacity);values[count++]=row.[:Field:];});
    auto active=std::span(values).first(count);
    std::ranges::sort(active);
    for(auto const& value:active) {
        auto const equal=std::ranges::equal_range(active,value);
        require(!equal.empty());
        auto hash=[](auto const& key) {return ctdb::detail::present(key)?std::hash<std::uint64_t>{}(ctdb::detail::unbox(key).storage_bits()):0;};
        for(auto const& peer:equal)require(hash(value)==hash(peer));
        auto const original=table.size();std::size_t seen{};
        table.for_each([&](auto const& row){if(row.[:Field:]==value)++seen;});
        require(static_cast<std::size_t>(std::ranges::distance(equal))==seen && original==count);
    }
}
