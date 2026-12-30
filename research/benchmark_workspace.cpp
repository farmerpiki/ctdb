#include <print>
// Isolate construction: identical per-field storage, old eager array vs live rowset.
#include <ctdb/sql_mutation.hpp>
#include <chrono>
#include <cstdio>
struct Row {
    std::int32_t id;
    [[=ctdb::max_bytes{8}]] std::string_view small;
    [[=ctdb::max_bytes{2048}]] std::string_view large;
};
using Stored=ctdb::detail::row_codec<Row>::stored_type;
struct Eager { std::array<Stored,128> data{}; std::size_t size{}; };
using Live=ctdb::sql::mutation_detail::rowset<Row,128>;
template<class Work> double measure() {
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<1000;++i){ Work work; asm volatile("" : : "g"(&work) : "memory"); }
    return std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/1000;
}
int main(){
    std::array<double,9> eager{},live{};
    for(unsigned i=0;i<9;++i){
        if(i%2){live[i]=measure<Live>();eager[i]=measure<Eager>();}
        else {eager[i]=measure<Eager>();live[i]=measure<Live>();}
    }
    std::ranges::sort(eager);std::ranges::sort(live);
    std::print("construction eager_ns={:.3f} live_ns={:.3f} eager_bytes={} live_bytes={} rounds=9 constructions_per_round=1000\n", eager[4],live[4],sizeof(Eager),sizeof(Live));
}
