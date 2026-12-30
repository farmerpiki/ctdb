#pragma once
#include <ctdb/ctdb.hpp>
#include <ctdb/decimal.hpp>
#include <ctdb/array_value.hpp>
#include <ctdb/timestamp.hpp>
#include <ctdb/detail/utf8.hpp>
#include <ctdb/detail/string_ops.hpp>
#include <charconv>
#include <concepts>
#include <tuple>

namespace ctdb::detail {
// Explicit casts (and ||) use BOOLEAN's text cast. CONCAT uses each type's
// output spelling, including t/f and untrimmed CHAR padding.
enum class scalar_text_style { cast,output };
template<class T>inline constexpr std::size_t scalar_text_capacity=[] {
    if constexpr(bounded_array<T>) {
        if constexpr(std::convertible_to<typename T::element_type,std::string_view>)return T::text_bytes*2+T::capacity*5+2;
        else return T::capacity*(scalar_text_capacity<typename T::element_type>+5)+2;
    } else if constexpr(std::same_as<T,bool>)return std::size_t{5};
    else if constexpr(std::signed_integral<T>)return std::size_t{21};
    else if constexpr(std::same_as<T,numeric_integer>)return numeric_integer::decimal_capacity+1;
    else if constexpr(std::same_as<T,decimal_value>)return decimal_value::text_capacity;
    else if constexpr(std::same_as<T,floating_value> || std::same_as<T,real_value>)return std::size_t{64};
    else if constexpr(std::same_as<T,date_value>)return std::tuple_size_v<decltype(date_text::bytes)>;
    else if constexpr(std::same_as<T,time_value>)return std::tuple_size_v<decltype(time_text::bytes)>;
    else if constexpr(std::same_as<T,timestamp_value> || std::same_as<T,zoned_timestamp_value>)return std::tuple_size_v<decltype(timestamp_text::bytes)>;
    else if constexpr(fixed_scalar<T> || packed_bits<T>)return T::text_capacity;
    else if constexpr(std::same_as<T,internal_char>)return std::size_t{4};
    else return std::size_t{};
}();
template<scalar_text_style Style=scalar_text_style::cast,class T>
constexpr auto scalar_text_value(T const& value) {
    if constexpr(std::convertible_to<T,std::string_view>) {
        auto const text=[&] {
            if constexpr(Style==scalar_text_style::output)return raw_text(value);
            else return std::string_view(value);
        }();
        return std::expected<std::string_view,error>(text);
    } else if constexpr(std::same_as<T,bool>) {
        auto const text=Style==scalar_text_style::cast?(value?"true":"false"):(value?"t":"f");
        return std::expected<std::string_view,error>(text);
    } else {
        static_assert(scalar_text_capacity<T>!=0,"ctdb: unsupported scalar text output");
        using Result=text_value<scalar_text_capacity<T>>;
        if constexpr(bounded_array<T>) {
            text_builder<scalar_text_capacity<T>> output;output.append("{");bool first=true;
            for(auto const& element:value.values()) {
                if(!first){output.append(",");}first=false;
                if(!element){output.append("NULL");continue;}
                auto const formatted=scalar_text_value<scalar_text_style::output>(*element);
                if(!formatted)return std::expected<Result,error>(std::unexpected(formatted.error()));
                auto const text=std::string_view(*formatted);
                bool quote=false;
                if constexpr(std::convertible_to<typename T::element_type,std::string_view>) {
                    quote=text.empty() || (text.size()==4 && (text[0]=='n'||text[0]=='N') && (text[1]=='u'||text[1]=='U') && (text[2]=='l'||text[2]=='L') && (text[3]=='l'||text[3]=='L')) || text.find_first_of("{},\"\\ \t\n\r\f\v")!=text.npos;
                }
                if(quote)output.append("\"");
                for(char c:text) {
                    if(quote && (c=='\"' || c=='\\'))output.append("\\");
                    output.append(std::string_view(&c,1));
                }
                if(quote)output.append("\"");
            }
            output.append("}");return std::expected<Result,error>(std::move(output.value));
        } else if constexpr(std::same_as<T,date_value> || std::same_as<T,time_value> || std::same_as<T,timestamp_value> || std::same_as<T,zoned_timestamp_value>) {
            auto const valid=[&] {
                if constexpr(std::same_as<T,date_value>)return valid_date(value);
                else if constexpr(std::same_as<T,timestamp_value> || std::same_as<T,zoned_timestamp_value>)return valid_timestamp(value);
                else return value.microseconds>=0 && value.microseconds<=microseconds_per_day;
            }();
            if(!valid)return std::expected<Result,error>(std::unexpected(error::datetime_overflow));
            auto const formatted=[&] {
                if constexpr(std::same_as<T,date_value>)return format_date(value);
                else if constexpr(std::same_as<T,time_value>)return format_time(value);
                else return format_timestamp(value);
            }();
            return std::expected<Result,error>(Result(formatted.view()));
        } else if constexpr(std::same_as<T,internal_char>)
            return std::expected<Result,error>(Result(internal_char_text(value)));
        else {
            Result result;
            auto const written=[&] {
                auto const first=result.bytes.data(),last=first+result.bytes.size();
                if constexpr(std::signed_integral<T>)return std::to_chars(first,last,value);
                else return value.to_chars(first,last);
            }();
            if(written.ec!=std::errc{})return std::expected<Result,error>(std::unexpected(error::numeric_overflow));
            result.length=written.ptr-result.bytes.data();
            return std::expected<Result,error>(std::move(result));
        }
    }
}
// One bounded output buffer; NULL values do not consume a separator.
template<std::size_t Capacity,bool Checked>struct concatenation_state {
    text_builder<Capacity> output;
    std::string_view separator;
    bool have_value=false,discard=false;
    status append(std::string_view value) {
        if constexpr(Checked)if(!valid_utf8(value))return std::unexpected(error::invalid_text_encoding);
        if((have_value && !output.append(separator)) || !output.append(value))return std::unexpected(error::text_too_long);
        have_value=true;return {};
    }
};
}
