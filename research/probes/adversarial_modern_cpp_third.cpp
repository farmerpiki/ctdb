#include <ctdb/sql.hpp>
#include <chrono>
#include <cstdio>
using Table=ctdb::sql::create_table<"CREATE TABLE items(id INTEGER PRIMARY KEY,a TEXT NOT NULL,b TEXT NOT NULL,c TEXT NOT NULL)",64>;
using Catalog=ctdb::sql::catalog<Table>;
using Query=ctdb::sql::query<"SELECT id FROM items WHERE a LIKE 'alpha_%' AND b ILIKE '%BETA_%' AND c LIKE '%gamma_'",Catalog>;
int main() {
    static ctdb::table<Table::row_type,2048> table;
    for(int i=0;i<2048;++i) if(!table.insert({i,"alpha_12345",i%2 ? "head_beta_123" : "head_delta_123","prefix_gamma1"})) return 1;
    std::uint64_t sum{};
    constexpr unsigned rounds=500;
    auto const start=std::chrono::steady_clock::now();
    for(unsigned i=0;i<rounds;++i) {
        asm volatile("" ::: "memory");
        if(!Query{}.execute(ctdb::sql::bind<Catalog>(table),{},[&](auto row){sum+=row.id;})) return 2;
    }
    auto const elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    std::printf("2048 rows, three literal patterns: %.3f us/query; checksum=%llu\n",elapsed/rounds,static_cast<unsigned long long>(sum));
    return sum==524288000 ? 0 : 3;
}
