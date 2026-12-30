#include <ctdb/query_api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
#include "upstream/float_text_bits.hpp"
#ifndef CTDB_USE_MODULES
#include <random>
#endif
static_assert(ctdb::detail::floating_text_midpoint(1e23,"1e+23"));
static_assert(!ctdb::detail::floating_text_midpoint(1e23,"9.999999999999999e+22"));
static_assert(ctdb::detail::floating_text_midpoint(std::bit_cast<float>(std::uint32_t{0x510006a8}),"3.436672e+10"));
static_assert(!ctdb::detail::floating_text_midpoint(std::bit_cast<float>(std::uint32_t{0x510006a8}),"3.4366718e+10"));
static_assert(!ctdb::detail::decimal_binary("100000000000000000000"));
static_assert(!ctdb::detail::floating_text_midpoint(0.0,"0"));
static_assert(!ctdb::detail::floating_text_midpoint(std::numeric_limits<double>::denorm_min(),"5e-324"));
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";require(argc==1 || script || oracle);
    unsigned cases{};allocation_probe::scope allocations;
    auto check=[&]<class Float,class UInt>(UInt bits) {
        auto const value=std::bit_cast<Float>(bits);if(!std::isfinite(value))return;
        ++cases;std::array<char,64> text_buffer,precise_buffer;
        auto const output=ctdb::detail::format_floating(value,text_buffer.data(),text_buffer.data()+text_buffer.size());require(output.ec==std::errc{});
        auto const text=std::string_view(text_buffer.data(),output.ptr);
        Float parsed{};auto const read=std::from_chars(text.data(),text.data()+text.size(),parsed);
        require(read.ec==std::errc{} && read.ptr==text.data()+text.size() && std::bit_cast<UInt>(parsed)==bits);
        require(!ctdb::detail::floating_text_midpoint(value,text));
        if(script) {
            // Independent max_digits10 input retains the original bit pattern,
            // so an incorrect short spelling cannot validate itself in PostgreSQL.
            auto const precise=std::to_chars(precise_buffer.data(),precise_buffer.data()+precise_buffer.size(),value,
                std::chars_format::scientific,std::numeric_limits<Float>::max_digits10-1);require(precise.ec==std::errc{});
            std::println("\\echo CASE float_text_{}\nSELECT '{}'::FLOAT{}::TEXT;",cases,std::string_view(precise_buffer.data(),precise.ptr),sizeof(Float));
        } else if(oracle)std::println("CASE float_text_{}\n{}",cases,text);
    };
    for(auto bits:upstream_float4_bits)check.template operator()<float>(bits);
    for(auto bits:upstream_float8_bits)check.template operator()<double>(bits);
    require(cases==509);if(script || oracle)return 0;
    std::mt19937_64 random(20261005);
    for(unsigned i=0;i<10000;++i) {
        check.template operator()<float>(static_cast<std::uint32_t>(random()));
        check.template operator()<double>(random());
    }
    std::array<char,1> tiny;
    require(ctdb::detail::format_floating(1e23,tiny.data(),tiny.data()+tiny.size()).ec==std::errc::value_too_large);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
