#pragma once
#include <ctdb/ctdb.hpp>
#include <algorithm>
#include <array>
#include <concepts>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>

namespace ctdb {
namespace detail {
struct array_text_slice {std::size_t begin{},size{};};
struct empty_array_text {};
}
// One-dimensional computed SQL values. Offsets keep text views valid across
// ordinary copies/moves without pointer rebasing or per-element allocations.
template<class T,std::size_t Capacity,std::size_t TextBytes=4096>class array_value {
    static constexpr bool text=std::convertible_to<T,std::string_view>;
    static_assert(!text || TextBytes>0,"ctdb: text arrays require a positive byte budget");
    using storage_type=std::conditional_t<text,detail::array_text_slice,T>;
    std::array<std::optional<storage_type>,Capacity> elements_{};
    [[no_unique_address]] std::conditional_t<text,std::array<char,TextBytes>,detail::empty_array_text> bytes_{};
    std::size_t size_{},bytes_used_{};
public:
    using element_type=T;
    static constexpr std::size_t capacity=Capacity,text_bytes=TextBytes;
    constexpr array_value()=default;
    template<std::size_t OtherCapacity,std::size_t OtherBytes>requires(OtherCapacity<=Capacity && (!text || OtherBytes<=TextBytes))
    constexpr array_value(array_value<T,OtherCapacity,OtherBytes> const& other) {
        // Widening cannot fail: both element and byte budgets contain the source.
        for(auto const& element:other.values())(void)append<false>(element);
    }
    constexpr std::size_t size() const noexcept {return size_;}
    constexpr bool empty() const noexcept {return size_==0;}
    constexpr std::optional<T> operator[](std::size_t index) const {
        auto const& entry=elements_[index];
        if(!entry)return {};
        if constexpr(text)return T(std::string_view(bytes_.data()+entry->begin,entry->size));
        else return *entry;
    }
    constexpr auto values() const {
        return std::views::iota(std::size_t{},size_) | std::views::transform([this](auto index){return (*this)[index];});
    }
    template<bool Checked=true>constexpr status append(std::optional<T> value) {
        if(size_==Capacity)return std::unexpected(error::workspace_exhausted);
        if(!value)elements_[size_++].reset();
        else if constexpr(text) {
            auto const source=detail::raw_text(*value);
            if constexpr(Checked)if(!detail::valid_utf8(source))return std::unexpected(error::invalid_text_encoding);
            if(source.size()>TextBytes-bytes_used_)return std::unexpected(error::text_too_long);
            std::ranges::copy(source,bytes_.begin()+static_cast<std::ptrdiff_t>(bytes_used_));
            elements_[size_++]=detail::array_text_slice{bytes_used_,source.size()};bytes_used_+=source.size();
        } else elements_[size_++]=*value;
        return {};
    }
    template<bool Checked=true>constexpr status append(array_value const& other) {
        if(other.size_>Capacity-size_)return std::unexpected(error::workspace_exhausted);
        if constexpr(text)if(other.bytes_used_>TextBytes-bytes_used_)return std::unexpected(error::text_too_long);
        // Snapshot the extent so self-append has bounded, ordinary semantics.
        auto const count=other.size_;
        for(std::size_t i=0;i<count;++i)if(auto result=append<Checked>(other[i]);!result)return result;
        return {};
    }
    constexpr bool operator==(array_value const& other) const {return std::ranges::equal(values(),other.values());}
};
namespace detail {
template<class>inline constexpr bool bounded_array=false;
template<class T,std::size_t Capacity,std::size_t Bytes>inline constexpr bool bounded_array<array_value<T,Capacity,Bytes>> =true;
consteval bool array_type(std::meta::info type) {
    if(type==std::meta::info{})return false;
    type=scalar_type(type);
    return std::meta::has_template_arguments(type) && std::meta::template_of(type)==^^ctdb::array_value;
}
consteval std::meta::info array_element(std::meta::info type) {return std::meta::template_arguments_of(scalar_type(type))[0];}
consteval std::size_t array_text_bytes(std::meta::info type) {return std::meta::extract<std::size_t>(std::meta::template_arguments_of(scalar_type(type))[2]);}
consteval std::size_t array_capacity(std::meta::info type) {return std::meta::extract<std::size_t>(std::meta::template_arguments_of(scalar_type(type))[1]);}
}
}
