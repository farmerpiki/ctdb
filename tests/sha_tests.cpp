#ifndef CTDB_USE_MODULES
#include <cstdlib>
#include <print>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"

#include "digest_test_support.hpp"
static_assert(matches(ctdb::detail::sha1_bytes("abc"),"a9993e364706816aba3e25717850c26c9cd0d89d"));
static_assert(matches(ctdb::detail::sha2_bytes<256>("abc"),"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
static_assert(matches(ctdb::detail::sha2_bytes<512>("abc"),"ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"));
int main() {
    allocation_probe::scope allocations;
    std::array<char,1000> data;
    for(std::size_t i=0;i<data.size();++i)data[i]=static_cast<char>((i*37+11)%256);
    auto check=[&](std::string_view name,std::size_t size,std::string_view expected) {
        auto const input=std::string_view(data.data(),size);
        bool const valid=name=="sha1"?matches(ctdb::detail::sha1_bytes(input),expected):
            name=="sha224"?matches(ctdb::detail::sha2_bytes<224>(input),expected):
            name=="sha256"?matches(ctdb::detail::sha2_bytes<256>(input),expected):
            name=="sha384"?matches(ctdb::detail::sha2_bytes<384>(input),expected):
            matches(ctdb::detail::sha2_bytes<512>(input),expected);
        if(!valid) {std::println(stderr,"{} failed at {} bytes",name,size);std::abort();}
    };
#include "sha_cases.inc"
    if(allocation_probe::observed.cpp_allocations || allocation_probe::observed.c_allocations)std::abort();
}
