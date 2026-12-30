#pragma once
#include <ctdb/detail/sql_parser.hpp>
#include <ctdb/detail/text_input.hpp>
#include <ctdb/detail/time_input.hpp>
#include <ctdb/detail/date_input.hpp>
#include <ctdb/detail/timestamp_input.hpp>

namespace ctdb::sql::detail {
template<class Float>constexpr ctdb::status validate_float_input(std::string_view input) {
    if !consteval {
        auto const parsed=ctdb::detail::parse_floating<Float>(input);
        if(!parsed)return std::unexpected(parsed.error()==std::errc::result_out_of_range?ctdb::error::numeric_overflow:ctdb::error::invalid_text_representation);
        return {};
    } else {
        input=ctdb::detail::trim_input(input);
        if(input.starts_with('+') || input.starts_with('-'))input.remove_prefix(1);
        auto matches=[&](std::string_view word){return std::ranges::equal(input,word,{},ctdb::detail::ascii_fold);};
        if(matches("nan") || matches("inf") || matches("infinity"))return {};
        long double value{};int fraction{},exponent{};bool digit=false,point=false;
        auto const e=input.find_first_of("eE");auto const mantissa=input.substr(0,e);
        for(char c:mantissa) {
            if(c=='.' && !point){point=true;continue;}
            if(c<'0' || c>'9')return std::unexpected(ctdb::error::invalid_text_representation);
            value=value*10+(c-'0');digit=true;if(point)++fraction;
        }
        if(!digit)return std::unexpected(ctdb::error::invalid_text_representation);
        if(e!=input.npos) {
            auto suffix=input.substr(e+1);if(suffix.starts_with('+'))suffix.remove_prefix(1);
            auto const parsed=std::from_chars(suffix.data(),suffix.data()+suffix.size(),exponent);
            if(parsed.ptr!=suffix.data()+suffix.size() || parsed.ec==std::errc::invalid_argument)return std::unexpected(ctdb::error::invalid_text_representation);
            if(parsed.ec==std::errc::result_out_of_range)return value==0?ctdb::status{}:ctdb::status(std::unexpected(ctdb::error::numeric_overflow));
        }
        if(value==0)return {};
        auto const power=static_cast<long long>(exponent)-fraction;
        if(power>5000 || power < -5000)return std::unexpected(ctdb::error::numeric_overflow);
        for(long long i=0;i<power;++i)value*=10;
        for(long long i=0;i>power;--i)value/=10;
        auto const high=static_cast<long double>(std::numeric_limits<Float>::max()),low=static_cast<long double>(std::numeric_limits<Float>::denorm_min());
        if(value>high*2 || value<low/4)return std::unexpected(ctdb::error::numeric_overflow);
        if(value>high/2 || value<low*2)throw "ctdb SQL: floating error details near rounding boundaries require runtime validation";
        return {};
    }
}
struct int2vector_validation { ctdb::status result; std::string_view failed_element; };
constexpr int2vector_validation validate_int2vector(std::string_view value) {
    while(!value.empty() && ctdb::detail::input_space(value.front()))value.remove_prefix(1);
    while(!value.empty()) {
        while(!value.empty() && value.front()==' ')value.remove_prefix(1);
        if(value.empty())break;
        // Keep token boundaries identical for constant and runtime evaluation.
        std::size_t end{};
        while(end<value.size() && value[end]!=' ')++end;
        auto const token=value.substr(0,end);
        auto digits=token;
        if(digits.front()=='+')digits.remove_prefix(1);
        std::int16_t item{};
        auto const parsed=std::from_chars(digits.data(),digits.data()+digits.size(),item);
        if(parsed.ec!=std::errc{} || parsed.ptr!=digits.data()+digits.size())
            return {std::unexpected(parsed.ec==std::errc::result_out_of_range?ctdb::error::numeric_overflow:ctdb::error::invalid_text_representation),token};
        value.remove_prefix(token.size());
    }
    return {{},{}};
}
struct oidvector_validation {ctdb::status result;std::string_view failed_element;};
constexpr oidvector_validation validate_oidvector(std::string_view text) {
    while(true) {
        while(!text.empty() && ctdb::detail::input_space(text.front()))text.remove_prefix(1);
        if(text.empty())return {{},{}};
        auto const element=ctdb::detail::parse_oid_token(text);
        if(!element)return {std::unexpected(element.error()==std::errc::result_out_of_range?ctdb::error::numeric_overflow:ctdb::error::invalid_text_representation),text};
        text.remove_prefix(element->consumed);
    }
}
// Reuse the ordinary conversion routines; validation changes error delivery,
// never the accepted input language or overflow rules.
constexpr ctdb::status validate_input(std::string_view value,data_type type,std::size_t width=0,date_order order=date_order::mdy) {
    if(type==data_type::int2vector)return validate_int2vector(value).result;
    if(type==data_type::oidvector)return validate_oidvector(value).result;
    auto discard=[](auto result)->ctdb::status {
        if(!result)return std::unexpected(result.error());
        return {};
    };
    switch(type) {
    case data_type::bit:
    case data_type::varbit: {
        auto const parsed=ctdb::inspect_bits(value);
        if(parsed.invalid)return std::unexpected(ctdb::error::invalid_text_representation);
        if(width && (parsed.count>width || (type==data_type::bit && parsed.count!=width)))return std::unexpected(ctdb::error::bit_length_mismatch);
        return {};
    }
    case data_type::floating:return validate_float_input<double>(value);
    case data_type::real:return validate_float_input<float>(value);
    case data_type::boolean:return discard(ctdb::detail::text_input<bool>(value));
    case data_type::smallint:return discard(ctdb::detail::text_input<std::int16_t>(value));
    case data_type::integer:return discard(ctdb::detail::text_input<std::int32_t>(value));
    case data_type::money:return discard(ctdb::detail::text_input<ctdb::money_value>(value));
    case data_type::oid:return discard(ctdb::detail::text_input<ctdb::oid_value>(value));
    case data_type::macaddr:return discard(ctdb::detail::text_input<ctdb::macaddr_value>(value));
    case data_type::pg_lsn:return discard(ctdb::detail::text_input<ctdb::pg_lsn_value>(value));
    case data_type::macaddr8:return discard(ctdb::detail::text_input<ctdb::macaddr8_value>(value));
    case data_type::bigint:return discard(ctdb::detail::text_input<std::int64_t>(value));
    case data_type::time:return discard(ctdb::detail::time_input(value,width?static_cast<unsigned>(width-1):6));
    case data_type::date:if(ctdb::detail::relative_date_offset(ctdb::detail::trim_input(value)))return {};else return discard(ctdb::detail::date_input(value,order));
    case data_type::timestamp:return discard(ctdb::detail::timestamp_input(value,width?static_cast<unsigned>(width-1):6));
    case data_type::name_type:return discard(ctdb::detail::normalize_name(value,63));
    case data_type::internal_char:return {};
    case data_type::character:return discard(ctdb::detail::normalize_character(value,width,std::max(width*4,value.size()),true));
    case data_type::text:
    case data_type::varchar:return discard(ctdb::detail::normalize_character(value,width,value.size(),false));
    default:throw "ctdb SQL: unsupported input validation type";
    }
}
constexpr std::string_view input_type_name(data_type type) {
    switch(type) {
    case data_type::bit:return "bit";
    case data_type::varbit:return "bit varying";
    case data_type::floating:return "double precision";
    case data_type::real:return "real";
    case data_type::boolean:return "boolean";
    case data_type::smallint:return "smallint";
    case data_type::int2vector:return "smallint";
    case data_type::integer:return "integer";
    case data_type::bigint:return "bigint";
    case data_type::money:return "money";
    case data_type::oid:
    case data_type::oidvector:return "oid";
    case data_type::macaddr:return "macaddr";
    case data_type::macaddr8:return "macaddr8";
    case data_type::pg_lsn:return "pg_lsn";
    case data_type::time:return "time";
    case data_type::date:return "date";
    case data_type::timestamp:return "timestamp";
    case data_type::varchar:return "character varying";
    case data_type::character:return "character";
    case data_type::internal_char:return "\"char\"";
    case data_type::name_type:return "name";
    case data_type::text:return "text";
    default:throw "ctdb SQL: input error details currently require BOOLEAN, integer or text types";
    }
}
constexpr std::string input_error_message(std::string_view value,data_type type,ctdb::error error,std::size_t width=0) {
    if(bit_data_type(type)) {
        auto const parsed=ctdb::inspect_bits(value);
        if(parsed.invalid)return "\""+std::string(1,*parsed.invalid)+"\" is not a valid "+(parsed.hex?"hexadecimal":"binary")+" digit";
        auto number=[](std::size_t n) {
            std::array<char,std::numeric_limits<std::size_t>::digits10+1> digits;
            auto const converted=std::to_chars(digits.data(),digits.data()+digits.size(),n);
            if(converted.ec!=std::errc{})throw "ctdb SQL: bit length formatting failed";
            return std::string(digits.data(),converted.ptr);
        };
        if(type==data_type::bit)return "bit string length "+number(parsed.count)+" does not match type bit("+number(width)+")";
        return "bit string too long for type bit varying("+number(width)+")";
    }
    if(type==data_type::int2vector)value=validate_int2vector(value).failed_element;
    if(type==data_type::oidvector)value=validate_oidvector(value).failed_element;
    if(type==data_type::macaddr && error==ctdb::error::numeric_overflow)return "invalid octet value in \"macaddr\" value: \""+std::string(value)+"\"";
    auto const name=input_type_name(type);
    if(error==ctdb::error::text_too_long) {
        std::array<char,std::numeric_limits<std::size_t>::digits10+1> digits;
        auto const converted=std::to_chars(digits.data(),digits.data()+digits.size(),width);
        if(converted.ec!=std::errc{})throw "ctdb SQL: input width formatting failed";
        return "value too long for type "+std::string(name)+"("+std::string(digits.data(),converted.ptr)+")";
    }
    if(error==ctdb::error::numeric_overflow && (type==data_type::real || type==data_type::floating))return "\""+std::string(value)+"\" is out of range for type "+std::string(name);
    if(error==ctdb::error::numeric_overflow)
        return "value \""+std::string(value)+"\" is out of range for type "+std::string(name);
    if(error==ctdb::error::datetime_overflow && type==data_type::date) {
        auto const year_end=value.find('-');
        if(year_end>=7 && year_end!=value.npos)return "date out of range: \""+std::string(value)+"\"";
    }
    if(error==ctdb::error::datetime_overflow)
        return "date/time field value out of range: \""+std::string(value)+"\"";
    return "invalid input syntax for type "+std::string(name)+": \""+std::string(value)+"\"";
}
}
