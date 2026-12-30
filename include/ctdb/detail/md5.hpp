#pragma once
#include <ctdb/detail/byte_range.hpp>
#include <array>
#include <bit>
#include <cstdint>
#include <string_view>
#include <ranges>

namespace ctdb::detail {
// RFC 1321. Fixed-size state and block storage; usable during constant evaluation
// or at runtime. The input is bytes, including embedded zeroes, not a C string.
template<byte_input_range Bytes>
constexpr std::array<char,16> md5_range(Bytes const& input) noexcept {
    constexpr std::array<std::uint32_t,64> constants{
        0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
        0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
        0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
        0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
        0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
        0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
        0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
        0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
    constexpr std::array rotations{7,12,17,22,5,9,14,20,4,11,16,23,6,10,15,21};
    std::array<std::uint32_t,4> state{0x67452301,0xefcdab89,0x98badcfe,0x10325476};
    auto compress=[&](auto const& block) {
        auto [a,b,c,d]=state;
        for(unsigned i=0;i<64;++i) {
            auto const round=i/16;
            auto const f=round==0 ? (b&c)|(~b&d) : round==1 ? (d&b)|(~d&c) : round==2 ? b^c^d : c^(b|~d);
            auto const g=round==0 ? i : round==1 ? (5*i+1)%16 : round==2 ? (3*i+5)%16 : (7*i)%16;
            auto const next=b+std::rotl(a+f+constants[i]+block[g],rotations[round*4+i%4]);
            a=d;d=c;c=b;b=next;
        }
        state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;
    };
    std::array<std::uint32_t,16> block{};
    std::size_t used{};
    auto byte=[&](unsigned char value) {
        block[used/4]|=std::uint32_t{value}<<(8*(used%4));
        if(++used==64) {compress(block);block.fill(0);used=0;}
    };
    auto const bits=static_cast<std::uint64_t>(std::ranges::size(input))*8;
    for(unsigned char value:input)byte(value);
    byte(0x80);
    while(used!=56)byte(0);
    for(unsigned i=0;i<8;++i)byte(static_cast<unsigned char>(bits>>(8*i)));
    std::array<char,16> result{};
    for(unsigned i=0;i<16;++i)result[i]=static_cast<char>((state[i/4]>>(8*(i%4)))&255);
    return result;
}
constexpr std::array<char,16> md5_bytes(std::string_view input) noexcept {return md5_range(input);}
constexpr std::array<char,32> md5_hex(std::string_view input) noexcept {
    auto const bytes=md5_bytes(input);
    std::array<char,32> result{};
    constexpr std::string_view hex="0123456789abcdef";
    for(unsigned i=0;i<bytes.size();++i) {
        auto const value=static_cast<unsigned char>(bytes[i]);
        result[2*i]=hex[value>>4];result[2*i+1]=hex[value&15];
    }
    return result;
}
}
