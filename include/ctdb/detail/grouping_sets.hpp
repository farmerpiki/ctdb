#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <span>

namespace ctdb::sql::detail {
// The compile-time algebra keeps duplicate sets until GROUP BY DISTINCT asks
// for their removal. Runtime plans contain only masks and set identities.
struct grouping_sets {
    static constexpr std::size_t capacity=256;
    std::array<std::uint64_t,capacity> masks{};
    std::size_t size{};
    constexpr auto rows() const {return std::span(masks).first(size);}
    constexpr void append(std::uint64_t mask) {
        if(size==capacity)throw "ctdb SQL: grouping expansion exceeds 256 sets";
        masks[size++]=mask;
    }
    constexpr void unite(grouping_sets const& other) {for(auto mask:other.rows())append(mask);}
    constexpr grouping_sets product(grouping_sets const& other) const {
        grouping_sets result;
        for(auto a:rows())for(auto b:other.rows())result.append(a|b);
        return result;
    }
    constexpr void distinct() {
        std::ranges::sort(std::span(masks).first(size));
        auto const removed=std::ranges::unique(std::span(masks).first(size));
        size=static_cast<std::size_t>(removed.begin()-std::span(masks).first(size).begin());
    }
};
constexpr grouping_sets singleton_group(std::uint64_t mask=0) {
    grouping_sets result;result.append(mask);return result;
}
constexpr grouping_sets expand_grouping(std::span<std::uint64_t const> units,bool cube) {
    auto result=singleton_group();
    if(cube)for(auto unit:units) {
        auto const count=result.size;
        for(std::size_t i=0;i<count;++i)result.append(result.masks[i]|unit);
    } else {
        std::uint64_t mask{};
        for(auto unit:units) {mask|=unit;result.append(mask);}
    }
    return result;
}
constexpr std::size_t grouping_capacity(std::size_t input,std::size_t sets) {
    input=std::max(input,std::size_t{1});
    if(input>std::numeric_limits<std::size_t>::max()/sets)throw "ctdb SQL: grouping capacity overflow";
    return input*sets;
}
}
