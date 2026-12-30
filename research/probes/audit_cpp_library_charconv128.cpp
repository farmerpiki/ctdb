// g++-16 -std=c++26 -O3 -Iinclude this_file.cpp -o /tmp/audit-charconv128
#include <ctdb/exact_integer.hpp>
#include <chrono>
#include <cstdio>
#include <limits>

constexpr bool boundary() {
    constexpr auto minimum=std::numeric_limits<__int128_t>::min();
    char chars[40]{};
    auto out=std::to_chars(chars,chars+40,minimum);
    if(out.ec!=std::errc{})return false;
    __int128_t back{};
    auto parsed=std::from_chars(chars,out.ptr,back);
    return parsed.ec==std::errc{} && parsed.ptr==out.ptr && back==minimum;
}
static_assert(boundary());
int main() {
    constexpr unsigned iterations=1'000'000;
    std::uint64_t total{};
    auto next=[](std::uint64_t& state,bool wide) {
        state=state*6364136223846793005ULL+1;
        __int128_t input=static_cast<std::int64_t>(state);
        if(wide)input*=static_cast<__int128_t>(1'000'000'000'000'000'000LL);
        return input;
    };
    for(bool wide:{false,true}) {
        std::uint64_t state=1234567;
        for(unsigned i=0;i<iterations;++i) {
            auto input=next(state,wide);
            char actual[145],expected[145];
            auto a=ctdb::numeric_integer(input).to_chars(actual,actual+145);
            auto e=std::to_chars(expected,expected+145,input);
            if(a.ec!=e.ec || std::string_view(actual,a.ptr)!=std::string_view(expected,e.ptr))return 2;
        }
        for(unsigned repetition=0;repetition<5;++repetition)for(unsigned position=0;position<2;++position) {
            bool library=(position+repetition)%2;
            state=1234567;
            std::uint64_t checksum{};
            auto start=std::chrono::steady_clock::now();
            for(unsigned i=0;i<iterations;++i) {
                auto input=next(state,wide);
                char chars[145];
                auto out=library ? std::to_chars(chars,chars+145,input)
                                 : ctdb::numeric_integer(input).to_chars(chars,chars+145);
                // Consume every emitted byte, not merely the prefix and length.
                for(char const* at=chars;at!=out.ptr;++at)checksum=checksum*31+static_cast<unsigned char>(*at);
            }
            auto elapsed=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/iterations;
            std::printf("%s repetition=%u %s %.2f ns/value checksum=%llu\n",wide?"wide":"64bit",repetition,library?"direct_charconv":"current_numeric",elapsed,static_cast<unsigned long long>(checksum));
            total+=checksum;
        }
    }
    return total==0;
}
