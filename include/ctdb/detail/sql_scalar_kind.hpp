#pragma once
#include <ctdb/decimal.hpp>

namespace ctdb::sql::detail {
constexpr std::size_t max_boolean_nodes = 128, max_ordering = 8, max_scalar_nodes = 128;
enum class scalar_kind { leaf, parse_ident, array_subscript, array_conversion, cash_words, cash_larger, cash_smaller, float_math, float_send, float_from_bits, array_literal, string_agg_arguments, to_date, sql_format, quote_text, number_format, mac_set7bit, input_valid, boolean_argument, temporal_part, date_trunc, numeric_round, numeric_trunc, numeric_floor, numeric_ceil, numeric_sign, numeric_sqrt, numeric_float_sqrt, numeric_cbrt, width_bucket, current_date, make_date, make_time, temporal_finite, repeat, md5, digest, hmac, bytea_literal, values_column, num_nulls, num_nonnulls, string_function, integer_function, cast, coercion, coalesce, greatest, least, nullif, conditional, simple_case, case_branch, add, subtract, multiply, divide, integral_quotient, remainder, concatenate, concat_call, concat_ws_call, concat_argument, positive, negate, absolute, boolean_value, reduction, grouping, grouping_argument };
// Operation payloads are typed independently of CAST typmods.
enum class truncation_field : unsigned { none, millennium, century, decade, year, quarter, month, week, day, hour, minute, second, millisecond, microsecond };
enum class extraction_field : unsigned { none, microsecond, millisecond, second, minute, hour, epoch, year, month, day, quarter, decade, century, millennium, isoyear, week, dow, isodow, doy, julian };
constexpr bool monotonic_extraction(extraction_field field) {
    return field==extraction_field::epoch || field==extraction_field::year || field==extraction_field::decade || field==extraction_field::century || field==extraction_field::millennium || field==extraction_field::isoyear || field==extraction_field::julian;
}
enum class quote_style { none, identifier, literal, nullable };
constexpr bool numeric_function(scalar_kind kind) {
    return kind==scalar_kind::numeric_round || kind==scalar_kind::numeric_trunc || kind==scalar_kind::numeric_floor || kind==scalar_kind::numeric_ceil || kind==scalar_kind::numeric_sign || kind==scalar_kind::numeric_sqrt || kind==scalar_kind::numeric_float_sqrt || kind==scalar_kind::numeric_cbrt;
}
constexpr ctdb::numeric_operation numeric_function_operation(scalar_kind kind) {
    switch(kind) {
        case scalar_kind::numeric_round:return ctdb::numeric_operation::round;
        case scalar_kind::numeric_trunc:return ctdb::numeric_operation::truncate;
        case scalar_kind::numeric_floor:return ctdb::numeric_operation::floor;
        case scalar_kind::numeric_ceil:return ctdb::numeric_operation::ceiling;
        case scalar_kind::numeric_sign:return ctdb::numeric_operation::sign;
        case scalar_kind::numeric_float_sqrt:
        case scalar_kind::numeric_sqrt:return ctdb::numeric_operation::square_root;
        case scalar_kind::numeric_cbrt:return ctdb::numeric_operation::cube_root;
        default:throw "ctdb: invalid numeric function kind";
    }
}

constexpr bool concat_function(scalar_kind kind) {return kind==scalar_kind::concat_call || kind==scalar_kind::concat_ws_call;}
constexpr bool null_count(scalar_kind kind) {return kind==scalar_kind::num_nulls || kind==scalar_kind::num_nonnulls;}
constexpr bool scalar_conversion(scalar_kind kind) {return kind==scalar_kind::cast || kind==scalar_kind::coercion;}
constexpr bool unary_arithmetic(scalar_kind kind) {
    return kind==scalar_kind::positive || kind==scalar_kind::negate || kind==scalar_kind::absolute;
}
constexpr bool extremum(scalar_kind kind) {return kind==scalar_kind::greatest || kind==scalar_kind::least;}
constexpr bool division(scalar_kind kind) {return kind==scalar_kind::divide || kind==scalar_kind::integral_quotient || kind==scalar_kind::remainder;}
} // namespace ctdb::sql::detail
