#pragma once
#include <ctdb/detail/byte_range.hpp>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <string_view>
#include <ranges>
#include <type_traits>

namespace ctdb::detail {
// FIPS 180-4 big-endian block encoding and padding. The compressor receives
// sixteen words, including the final 64-bit or 128-bit message length.
template<class Word,byte_input_range Bytes> constexpr void sha_blocks(Bytes const& input,auto&& compress) noexcept {
    static_assert(std::is_same_v<Word,std::uint32_t> || std::is_same_v<Word,std::uint64_t>);
    static_assert(std::numeric_limits<std::size_t>::digits<=64);
    constexpr auto word_bytes=sizeof(Word),block_bytes=16*word_bytes;
    std::array<Word,16> block{};
    std::size_t used{};
    auto byte=[&](unsigned char value) {
        block[used/word_bytes]|=Word{value}<<(8*(word_bytes-1-used%word_bytes));
        if(++used==block_bytes) {compress(block);block.fill(0);used=0;}
    };
    auto const length=static_cast<std::uint64_t>(std::ranges::size(input));
    for(unsigned char value:input)byte(value);
    byte(0x80);
    while(used!=block_bytes-2*word_bytes)byte(0);
    if constexpr(sizeof(Word)==8) {
        auto const high=length>>61;
        for(unsigned i=8;i!=0;--i)byte(static_cast<unsigned char>(high>>(8*(i-1))));
    }
    auto const low=length*8;
    for(unsigned i=8;i!=0;--i)byte(static_cast<unsigned char>(low>>(8*(i-1))));
}
template<std::size_t Bytes,class Word,std::size_t N>
constexpr std::array<char,Bytes> sha_result(std::array<Word,N> const& state) noexcept {
    static_assert(Bytes<=N*sizeof(Word));
    std::array<char,Bytes> result{};
    for(std::size_t i=0;i<Bytes;++i)
        result[i]=static_cast<char>((state[i/sizeof(Word)]>>(8*(sizeof(Word)-1-i%sizeof(Word))))&255);
    return result;
}
template<byte_input_range Bytes>
constexpr std::array<char,20> sha1_range(Bytes const& input) noexcept {
    std::array<std::uint32_t,5> state{0x67452301,0xefcdab89,0x98badcfe,0x10325476,0xc3d2e1f0};
    sha_blocks<std::uint32_t>(input,[&](auto words) {
        auto [a,b,c,d,e]=state;
        for(unsigned i=0;i<80;++i) {
            auto const slot=i%16;
            if(i>=16)words[slot]=std::rotl(words[(i-3)%16]^words[(i-8)%16]^words[(i-14)%16]^words[slot],1);
            auto const f=i<20 ? (b&c)|(~b&d) : i<40 ? b^c^d : i<60 ? (b&c)|(b&d)|(c&d) : b^c^d;
            auto const k=i<20 ? 0x5a827999u : i<40 ? 0x6ed9eba1u : i<60 ? 0x8f1bbcdcu : 0xca62c1d6u;
            auto const next=std::rotl(a,5)+f+e+k+words[slot];
            e=d;d=c;c=std::rotl(b,30);b=a;a=next;
        }
        state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;state[4]+=e;
    });
    return sha_result<20>(state);
}
constexpr std::array<char,20> sha1_bytes(std::string_view input) noexcept {return sha1_range(input);}
// SHA-224/256 and SHA-384/512 share their round structure. Select word width,
// rotations, IV and truncation at instantiation time, leaving no runtime switch.
template<unsigned Bits,byte_input_range Bytes> requires(Bits==224 || Bits==256 || Bits==384 || Bits==512)
constexpr auto sha2_range(Bytes const& input) noexcept {
    using Word=std::conditional_t<(Bits<=256),std::uint32_t,std::uint64_t>;
    constexpr bool wide=sizeof(Word)==8;
    constexpr auto constants=[] {
        if constexpr(wide)return std::array<std::uint64_t,80>{
        0x428a2f98d728ae22ull,0x7137449123ef65cdull,0xb5c0fbcfec4d3b2full,0xe9b5dba58189dbbcull,
        0x3956c25bf348b538ull,0x59f111f1b605d019ull,0x923f82a4af194f9bull,0xab1c5ed5da6d8118ull,
        0xd807aa98a3030242ull,0x12835b0145706fbeull,0x243185be4ee4b28cull,0x550c7dc3d5ffb4e2ull,
        0x72be5d74f27b896full,0x80deb1fe3b1696b1ull,0x9bdc06a725c71235ull,0xc19bf174cf692694ull,
        0xe49b69c19ef14ad2ull,0xefbe4786384f25e3ull,0x0fc19dc68b8cd5b5ull,0x240ca1cc77ac9c65ull,
        0x2de92c6f592b0275ull,0x4a7484aa6ea6e483ull,0x5cb0a9dcbd41fbd4ull,0x76f988da831153b5ull,
        0x983e5152ee66dfabull,0xa831c66d2db43210ull,0xb00327c898fb213full,0xbf597fc7beef0ee4ull,
        0xc6e00bf33da88fc2ull,0xd5a79147930aa725ull,0x06ca6351e003826full,0x142929670a0e6e70ull,
        0x27b70a8546d22ffcull,0x2e1b21385c26c926ull,0x4d2c6dfc5ac42aedull,0x53380d139d95b3dfull,
        0x650a73548baf63deull,0x766a0abb3c77b2a8ull,0x81c2c92e47edaee6ull,0x92722c851482353bull,
        0xa2bfe8a14cf10364ull,0xa81a664bbc423001ull,0xc24b8b70d0f89791ull,0xc76c51a30654be30ull,
        0xd192e819d6ef5218ull,0xd69906245565a910ull,0xf40e35855771202aull,0x106aa07032bbd1b8ull,
        0x19a4c116b8d2d0c8ull,0x1e376c085141ab53ull,0x2748774cdf8eeb99ull,0x34b0bcb5e19b48a8ull,
        0x391c0cb3c5c95a63ull,0x4ed8aa4ae3418acbull,0x5b9cca4f7763e373ull,0x682e6ff3d6b2b8a3ull,
        0x748f82ee5defb2fcull,0x78a5636f43172f60ull,0x84c87814a1f0ab72ull,0x8cc702081a6439ecull,
        0x90befffa23631e28ull,0xa4506cebde82bde9ull,0xbef9a3f7b2c67915ull,0xc67178f2e372532bull,
        0xca273eceea26619cull,0xd186b8c721c0c207ull,0xeada7dd6cde0eb1eull,0xf57d4f7fee6ed178ull,
        0x06f067aa72176fbaull,0x0a637dc5a2c898a6ull,0x113f9804bef90daeull,0x1b710b35131c471bull,
        0x28db77f523047d84ull,0x32caab7b40c72493ull,0x3c9ebe0a15c9bebcull,0x431d67c49c100d4cull,
        0x4cc5d4becb3e42b6ull,0x597f299cfc657e2aull,0x5fcb6fab3ad6faecull,0x6c44198c4a475817ull};
        else return std::array<std::uint32_t,64>{
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,
        0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,
        0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,
        0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,
        0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,
        0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,
        0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,
        0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
        0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
    }();
    auto state=[] {
        if constexpr(Bits==224)return std::array<Word,8>{0xc1059ed8,0x367cd507,0x3070dd17,0xf70e5939,0xffc00b31,0x68581511,0x64f98fa7,0xbefa4fa4};
        else if constexpr(Bits==256)return std::array<Word,8>{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
        else if constexpr(Bits==384)return std::array<Word,8>{0xcbbb9d5dc1059ed8,0x629a292a367cd507,0x9159015a3070dd17,0x152fecd8f70e5939,0x67332667ffc00b31,0x8eb44a8768581511,0xdb0c2e0d64f98fa7,0x47b5481dbefa4fa4};
        else return std::array<Word,8>{0x6a09e667f3bcc908,0xbb67ae8584caa73b,0x3c6ef372fe94f82b,0xa54ff53a5f1d36f1,0x510e527fade682d1,0x9b05688c2b3e6c1f,0x1f83d9abfb41bd6b,0x5be0cd19137e2179};
    }();
    sha_blocks<Word>(input,[&](auto words) {
        auto [a,b,c,d,e,f,g,h]=state;
        for(unsigned i=0;i<constants.size();++i) {
            auto const slot=i%16;
            if(i>=16) {
                auto const x=words[(i-15)%16],y=words[(i-2)%16];
                auto const small0=std::rotr(x,wide?1:7)^std::rotr(x,wide?8:18)^(x>>(wide?7:3));
                auto const small1=std::rotr(y,wide?19:17)^std::rotr(y,wide?61:19)^(y>>(wide?6:10));
                words[slot]+=small0+words[(i-7)%16]+small1;
            }
            auto const big0=std::rotr(a,wide?28:2)^std::rotr(a,wide?34:13)^std::rotr(a,wide?39:22);
            auto const big1=std::rotr(e,wide?14:6)^std::rotr(e,wide?18:11)^std::rotr(e,wide?41:25);
            auto const t1=h+big1+((e&f)^(~e&g))+constants[i]+words[slot];
            auto const t2=big0+((a&b)^(a&c)^(b&c));
            h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;
        state[4]+=e;state[5]+=f;state[6]+=g;state[7]+=h;
    });
    return sha_result<Bits/8>(state);
}
template<unsigned Bits> requires(Bits==224 || Bits==256 || Bits==384 || Bits==512)
constexpr auto sha2_bytes(std::string_view input) noexcept {return sha2_range<Bits>(input);}
}
