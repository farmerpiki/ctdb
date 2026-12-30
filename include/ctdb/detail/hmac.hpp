#pragma once
#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>

namespace ctdb::detail {
// RFC 2104. Concatenated views feed the existing hash block encoders without
// allocating or copying the message. Only the normalized key and digest are owned.
template<std::size_t BlockBytes>
constexpr auto hmac_bytes(std::string_view input,std::string_view key,auto hash) noexcept {
    std::array<char,BlockBytes> pad{};
    if(key.size()>BlockBytes) {
        auto const normalized=hash(key);
        static_assert(normalized.size()<=BlockBytes);
        std::ranges::copy(normalized,pad.begin());
    } else std::ranges::copy(key,pad.begin());
    for(auto& byte:pad)byte=static_cast<char>(static_cast<unsigned char>(byte)^0x36);
    auto const inner=hash(std::views::concat(pad,input));
    for(auto& byte:pad)byte=static_cast<char>(static_cast<unsigned char>(byte)^0x36^0x5c);
    return hash(std::views::concat(pad,inner));
}
}
