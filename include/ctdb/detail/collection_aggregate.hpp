#pragma once
#include <ctdb/array_value.hpp>
#include <ctdb/detail/scalar_text.hpp>

namespace ctdb::detail {
template<class Array>struct array_aggregate_state {
    Array value;
    std::size_t count{};
    template<class T>status append(T const& element) {
        using Element=Array::element_type;
        std::optional<Element> item;
        if(present(element))item=static_cast<Element>(unbox(element));
        auto const result=value.append(item);if(result)++count;return result;
    }
    status merge(array_aggregate_state const& other) {
        auto const result=value.append(other.value);if(result)count+=other.count;return result;
    }
    Array finish() const {return value;}
};
// Preserve the first delimiter so merging independently accumulated groups
// reproduces row-wise aggregation, including NULL and varying delimiters.
template<std::size_t Capacity,class Separator>struct string_aggregate_state {
    text_builder<Capacity> output;
    Separator first_separator{};
    std::size_t count{};
    status append(std::optional<std::string_view> value,Separator const& separator) {
        if(!value)return {};
        if(!valid_utf8(*value) || (present(separator) && !valid_utf8(std::string_view(unbox(separator)))))return std::unexpected(error::invalid_text_encoding);
        if(count && present(separator) && !output.append(std::string_view(unbox(separator))))return std::unexpected(error::text_too_long);
        if(!output.append(*value))return std::unexpected(error::text_too_long);
        if(!count)first_separator=separator;
        ++count;return {};
    }
    status merge(string_aggregate_state const& other) {
        if(!other.count)return {};
        if(!count){*this=other;return {};}
        if((present(other.first_separator) && !output.append(std::string_view(unbox(other.first_separator)))) || !output.append(std::string_view(other.output.value)))return std::unexpected(error::text_too_long);
        count+=other.count;return {};
    }
    auto finish() const {return output.value;}
};
}
