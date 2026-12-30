#ifndef CTDB_USE_MODULES
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <print>
#endif
#include <ctdb/api.hpp>
namespace ex=ctdb::execution;
using Definition=ctdb::sql::create_table<"CREATE TABLE items(id INTEGER PRIMARY KEY, value INTEGER NOT NULL)">;
using Schema=ctdb::sql::catalog<Definition>;
using Point=ctdb::sql::query<"SELECT value FROM items WHERE id=$1 AND value>=0",Schema>;
using Scan=ctdb::sql::query<"SELECT value FROM items WHERE value>=2000 OFFSET 3 LIMIT 17",Schema>;
static ctdb::table<Definition::row_type,4096> table;
static std::uint64_t checksum{};
void require(bool okay) {if(!okay)std::abort();}
struct sample {double ns;std::uint64_t checksum;};
template<class Function> sample measure(Function&& work,std::size_t iterations) {
    auto const before=checksum;
    auto const begin=std::chrono::steady_clock::now();
    for(std::size_t i=0;i<iterations;++i) {
        asm volatile("" ::: "memory");
        work(static_cast<int>((i*7919)%4096));
    }
    return {std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-begin).count()/iterations,checksum-before};
}
template<std::size_t Iterations,class Reference,class Composed,class SQL>
void compare(char const* name,Reference&& reference,Composed&& composed,SQL&& sql) {
    std::array<double,9> a{},b{},c{};
    for(int round=-1;round<9;++round) {
        sample x{},y{},z{};
        if(round%2) {x=measure(reference,Iterations);y=measure(composed,Iterations);z=measure(sql,Iterations);}
        else {z=measure(sql,Iterations);y=measure(composed,Iterations);x=measure(reference,Iterations);}
        require(x.checksum==y.checksum && y.checksum==z.checksum);
        if(round>=0) {a[round]=x.ns;b[round]=y.ns;c[round]=z.ns;}
    }
    std::ranges::sort(a);std::ranges::sort(b);std::ranges::sort(c);
    std::println("workload={} reference_ns={:.3f} composed_ns={:.3f} SQL_ns={:.3f}",name,a[4],b[4],c[4]);
}
int main() {
    for(int id=0;id<4096;++id)require(bool(table.insert({id,id})));
    auto const db=ctdb::sql::bind<Schema>(table);
    compare<100'000>("point",
        [](int id){require(table.with_key(id,[](auto const& row){if(row.value>=0)checksum+=row.value;}));},
        [](int id){
            auto rows=ex::scan(table) | ex::prefer(ex::by_key(id),ex::full_scan)
                | ex::filter([](auto const& row){return row.value>=0;})
                | ex::transform([](auto const& row){return row.value;});
            require(rows.for_each_while([](int value){checksum+=value;return true;}));
        },
        [&](int id){require(bool(Point{}.execute(db,{.p1=id},[](auto const& row){checksum+=row.value;})));});
    compare<10'000>("filter_offset_limit",
        [](int){
            int offset=3,remaining=17;
            table.for_each_while([&](auto const& row){
                if(row.value<2000)return true;
                if(offset) {--offset;return true;}
                checksum+=row.value;return --remaining!=0;
            });
        },
        [](int){
            constexpr auto recipe=ex::filter([](auto const& row){return row.value>=2000;})
                | ex::drop(3) | ex::take(17) | ex::transform([](auto const& row){return row.value;});
            (ex::scan(table)|recipe).for_each([](int value){checksum+=value;});
        },
        [&](int){require(bool(Scan{}.execute(db,[](auto const& row){checksum+=row.value;})));});
    std::println("rows=4096 checksum={}",checksum);
}
