#ifndef CTDB_USE_MODULES
#include <cstdlib>
#include <print>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "digest_test_support.hpp"

template<unsigned Bits> constexpr auto calculate(std::string_view input,std::string_view key) {
    return ctdb::detail::hmac_bytes<(Bits<=256?64:128)>(input,key,[](auto const& bytes) {
        if constexpr(Bits==0)return ctdb::detail::md5_range(bytes);
        else if constexpr(Bits==1)return ctdb::detail::sha1_range(bytes);
        else return ctdb::detail::sha2_range<Bits>(bytes);
    });
}
static_assert(matches(calculate<256>("The quick brown fox jumps over the lazy dog","key"),"f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8"));
template<unsigned Bits> void check(std::size_t size,std::size_t key_size,std::string_view expected) {
    std::array<char,257> data,key;
    for(std::size_t i=0;i<data.size();++i) {
        data[i]=static_cast<char>((i*37+11)%256);
        key[i]=static_cast<char>((i*19+128)%256);
    }
    if(!matches(calculate<Bits>({data.data(),size},{key.data(),key_size}),expected)) {
        std::println(stderr,"HMAC {} failed at data {}, key {}",Bits,size,key_size);std::abort();
    }
}
int main() {
    allocation_probe::scope allocations;
#include "hmac_cases.inc"
    if(allocation_probe::observed.cpp_allocations || allocation_probe::observed.c_allocations)std::abort();
}
