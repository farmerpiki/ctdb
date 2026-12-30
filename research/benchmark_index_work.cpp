#include <ctdb/ctdb.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <print>
#include <string_view>

struct Indexed {
    [[=ctdb::primary_key{}]] std::int64_t id;
    [[=ctdb::unique_key{0}]] std::int64_t code;
    [[=ctdb::unique_key{1}]] std::int64_t alternate;
    std::int64_t payload;
};
struct Primary {[[=ctdb::primary_key{}]] std::int64_t id;std::int64_t payload;};
static ctdb::table<Indexed,128> unique_rows;
static ctdb::table<Primary,128> primary_rows;
static std::uint64_t checksum;
void require(auto const& result) {if(!result)std::abort();}
template<class Work>void measure(std::string_view name,std::size_t operations,Work work) {
    std::array<double,9> samples;
    for(unsigned round=0;round<10;++round) {
        auto const start=std::chrono::steady_clock::now();work();
        auto const elapsed=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count();
        if(round)samples[round-1]=elapsed/operations;
    }
    std::ranges::sort(samples);
    std::println("workload={} median_ns_per_op={:.2f} min_ns_per_op={:.2f} max_ns_per_op={:.2f}",
        name,samples[4],samples.front(),samples.back());
}
int main() {
    constexpr std::int64_t buckets=257;
    constexpr std::size_t operations=100'000;
    for(std::int64_t i=0;i<128;++i) {
        require(unique_rows.insert({i,i*buckets,(i+128)*buckets,0}));
        require(primary_rows.insert({i*buckets,0}));
    }
    measure("payload_replace_unique_collisions",operations,[] {
        for(std::size_t i=0;i<operations;++i) {
            auto const key=static_cast<std::int64_t>(i%128);
            require(unique_rows.replace(key,{key,key*buckets,(key+128)*buckets,static_cast<std::int64_t>(i)}));
            require(unique_rows.with_key(key,[](auto row){checksum+=row.payload;}));
        }
    });
    measure("change_one_unique_key",operations,[] {
        for(std::size_t i=0;i<operations;++i) {
            auto const key=static_cast<std::int64_t>(i%128);
            // Alternate disjoint key sets; the second UNIQUE remains unchanged.
            auto const code=key+static_cast<std::int64_t>((i/128)%2)*128;
            require(unique_rows.replace(key,{key,code*buckets,(key+128)*buckets,static_cast<std::int64_t>(i)}));
            require(unique_rows.with_key(key,[](auto row){checksum+=row.code;}));
        }
    });
    require(primary_rows.erase(127*buckets));
    measure("insert_primary_collision_cluster",10'000,[] {
        for(std::int64_t i=128;i<10'128;++i) {
            auto const key=i*buckets;
            require(primary_rows.insert({key,i}));
            require(primary_rows.with_key(key,[](auto row){checksum+=row.payload;}));
            require(primary_rows.erase(key));
        }
    });
    std::println("checksum={}",checksum);
}
