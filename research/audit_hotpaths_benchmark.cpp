#include <ctdb/ctdb.hpp>
#include <ctdb/detail/string_ops.hpp>
#include <chrono>
#include <cstdlib>
#include <print>
#include <string>

struct WideRow {
    [[=ctdb::primary_key{}]] std::int64_t id;
    [[=ctdb::unique_key{0}]] std::int64_t code;
    [[=ctdb::max_bytes{1024}]] std::string_view a;
    [[=ctdb::max_bytes{1024}]] std::string_view b;
    [[=ctdb::max_bytes{1024}]] std::string_view c;
    [[=ctdb::max_bytes{1024}]] std::string_view d;
    std::int64_t x,y,z,w;
};
static ctdb::table<WideRow,256> rows;
static std::uint64_t checksum;
void require(auto const& result) {if(!result)std::abort();}
template<class Work> void measure(std::string_view name,std::size_t operations,Work work) {
    std::array<double,9> times;
    for(std::size_t round=0;round<10;++round) {
        auto const start=std::chrono::steady_clock::now();work();
        auto const elapsed=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count();
        if(round)times[round-1]=elapsed/operations;
    }
    std::ranges::sort(times);
    std::println("workload={} median_ns_per_op={:.2f} min_ns_per_op={:.2f} max_ns_per_op={:.2f}",name,times[4],times.front(),times.back());
}
int main() {
    constexpr std::size_t operations=100'000;
    require(rows.insert({0,0,"a","b","c","d",1,2,3,4}));
    for(std::int64_t i=1;i<10'000;++i) {
        require(rows.insert({i,i,"a","b","c","d",1,2,3,4}));require(rows.erase(i));
    }
    measure("primary_churn_miss",operations,[] {
        for(std::size_t i=0;i<operations;++i)checksum+=rows.contains(static_cast<std::int64_t>(i+10'000));
    });
    measure("unique_churn_miss",operations,[] {
        for(std::size_t i=0;i<operations;++i) {
            WideRow probe{};probe.code=static_cast<std::int64_t>(i+10'000);
            checksum+=rows.with_unique<^^WideRow::code>(probe,[](auto){});
        }
    });
    require(rows.erase(0));
    for(std::int64_t i=0;i<256;++i)require(rows.insert({i,i*513,"a","b","c","d",1,2,3,4}));
    measure("wide_unique_collision_hit",operations,[] {
        for(std::size_t i=0;i<operations;++i) {
            WideRow probe{};probe.code=static_cast<std::int64_t>(i%256)*513;
            require(rows.with_unique<^^WideRow::code>(probe,[](auto row){checksum+=row.id;}));
        }
    });
    std::string input="   x";
    for(int i=0;i<8192;++i)input+="é";
    using F=ctdb::detail::string_function;
    auto run=[&]<F Function,bool Checked>(std::string_view label) {
        measure(label,10'000,[&] {
            for(int i=0;i<10'000;++i) {
                auto const result=ctdb::detail::string_value<Function,Checked>(input," ",4+i%2,3);
                require(result);checksum+=result->size();
            }
        });
    };
    run.template operator()<F::left,false>("left_validated_input");
    run.template operator()<F::ltrim,false>("ltrim_validated_input");
    run.template operator()<F::substring,false>("substring_validated_input");
    run.template operator()<F::left,true>("left_checked_input");
    run.template operator()<F::ltrim,true>("ltrim_checked_input");
    run.template operator()<F::substring,true>("substring_checked_input");
    std::println("checksum={}",checksum);
}
