#pragma once
#include <concepts>
#include <ranges>

namespace ctdb::detail {
// Hash encoders consume a sized range through a const reference, including
// concatenated views. Contiguous storage and ownership are not required.
template<class Range>
concept byte_input_range = std::ranges::input_range<Range const>
    && std::ranges::sized_range<Range const>
    && std::convertible_to<std::ranges::range_reference_t<Range const>,unsigned char>;
}
