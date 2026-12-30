#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/query_api.hpp>
#include "allocation_probe.hpp"

using Definition = ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL)">;
using Schema = ctdb::sql::catalog<Definition>;
using Row = Definition::row_type;
using Table = ctdb::table<Row, 64>;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__); std::abort(); } } while(false)

// Observe the storage seam to verify the access path, not just matching results.
struct Indexed : Table {
    mutable unsigned scans{}, lookups{};
    template<class F> bool with_key(key_type key, F&& f) const {
        ++lookups; return Table::with_key(key, std::forward<F>(f));
    }
    template<class F> bool for_each_while(F&& f) const {
        ++scans; return Table::for_each_while(std::forward<F>(f));
    }
};
struct Scan {
    using row_type = Row;
    Table const& table;
    template<class F> bool for_each_while(F&& f) const { return table.for_each_while(std::forward<F>(f)); }
    template<class F> void read_scope(F&& f) const { table.read_scope(std::forward<F>(f)); }
};
using Point = ctdb::sql::query<"SELECT id, amount FROM items WHERE id=$1 AND (amount >= $2 OR amount=-1)",Schema>;
using Literal = ctdb::sql::query<"SELECT id FROM items WHERE id=-2",Schema>;
using Or = ctdb::sql::query<"SELECT id FROM items WHERE id=$1 OR id=2",Schema>;
using Not = ctdb::sql::query<"SELECT id FROM items WHERE NOT (id=$1)",Schema>;
using Contradiction = ctdb::sql::query<"SELECT id FROM items WHERE id=$1 AND id=$2",Schema>;
using Stats = ctdb::sql::query<"SELECT COUNT(*) AS n, SUM(amount) AS total FROM items WHERE id=$1",Schema>;
using Page = ctdb::sql::query<"SELECT id FROM items WHERE id=$1 ORDER BY id LIMIT 1 OFFSET 1",Schema>;
using Join = ctdb::sql::query<"SELECT a.id FROM items a JOIN items b ON a.id=b.id WHERE a.id=$1",Schema>;
static_assert(Point::uses_primary_key_lookup && Literal::uses_primary_key_lookup);
static_assert(!Or::uses_primary_key_lookup && !Not::uses_primary_key_lookup);
static_assert(Join::uses_primary_key_lookup && Join::uses_primary_key_join);
using LaterKey=ctdb::sql::query<"SELECT a.id FROM items a JOIN items b ON a.amount=b.amount AND a.id=b.id",Schema>;
using WhereKey=ctdb::sql::query<"SELECT a.id FROM items a JOIN items b ON a.amount=b.amount WHERE a.id=b.id",Schema>;
using RightKey=ctdb::sql::query<"SELECT a.id FROM items a RIGHT JOIN items b ON a.amount=b.amount AND a.id=b.id",Schema>;
using FullKey=ctdb::sql::query<"SELECT a.id FROM items a FULL JOIN items b ON a.amount=b.amount AND a.id=b.id",Schema>;
using RightPartial=ctdb::sql::query<"SELECT a.id FROM items a RIGHT JOIN items b ON a.id=b.id AND a.id<0",Schema>;
using FullPartial=ctdb::sql::query<"SELECT a.id FROM items a FULL JOIN items b ON a.id=b.id AND a.id<0",Schema>;
static_assert(LaterKey::uses_primary_key_join && WhereKey::uses_primary_key_join && RightKey::uses_primary_key_join && FullKey::uses_primary_key_join);


int main() {
    allocation_probe::scope counting;
    Indexed table;
    for(int id=-10;id<30;++id) CHECK(table.insert({id,id*3}));
    Scan scan{table};
    const auto db=ctdb::sql::bind<Schema>(table);
    const auto scanned=ctdb::sql::bind<Schema>(scan);
    for(int id=-12;id<32;++id) for(int threshold=-35;threshold<90;threshold+=11) {
        unsigned count{}, expected{}; int sum{}, reference{};
        CHECK(Point{}.execute(db,{.p1=id,.p2=threshold},[&](auto row){++count;sum+=row.amount;}));
        CHECK(Point{}.execute(scanned,{.p1=id,.p2=threshold},[&](auto row){++expected;reference+=row.amount;}));
        CHECK(count==expected && sum==reference && table.scans==0);
    }
    CHECK(table.lookups>0);
    CHECK(Literal{}.execute(db,[](auto row){CHECK(row.id==-2);}));
    CHECK(Contradiction{}.execute(db,{.p1=1,.p2=2},[](auto){CHECK(false);}));
    CHECK(Stats{}.execute(db,{.p1=100},[](auto row){CHECK(row.n==0 && !row.total);}));
    CHECK(Stats{}.execute(db,{.p1=3},[](auto row){CHECK(row.n==1 && row.total==9);}));
    std::array<Page::workspace_type,4> scratch{};
    CHECK(Page{}.execute(db,{.p1=2},[](auto){CHECK(false);},scratch));
    CHECK(Join{}.execute(db,{.p1=2},[](auto row){CHECK(row.id==2);}));
    CHECK(table.scans==0);
    auto compare=[&]<class Query>(unsigned expected=40) {
        unsigned indexed{},fallback{};
        CHECK(Query{}.execute(db,[&](auto){++indexed;}));
        CHECK(Query{}.execute(scanned,[&](auto){++fallback;}));
        CHECK(indexed==expected && fallback==indexed);
    };
    compare.template operator()<LaterKey>();compare.template operator()<WhereKey>();
    compare.template operator()<RightKey>();compare.template operator()<FullKey>();
    compare.template operator()<RightPartial>();compare.template operator()<FullPartial>(70);
    table.scans=0;
    unsigned count{};
    CHECK(Or{}.execute(db,{.p1=1},[&](auto){++count;}));CHECK(count==2 && table.scans==1);
    count=0; CHECK(Not{}.execute(db,{.p1=1},[&](auto){++count;}));CHECK(count==39 && table.scans==2);
    // Reader protection remains in force while indexed rows are borrowed.
    CHECK(Literal{}.execute(db,[&](auto){auto result=table.erase(-2);CHECK(!result && result.error()==ctdb::error::readers_active);}));
    CHECK(table.erase(-2));CHECK(Literal{}.execute(db,[](auto){CHECK(false);}));
    CHECK(table.insert({-2,99}));CHECK(Literal{}.execute(db,[](auto row){CHECK(row.id==-2);}));
    // Erasing distinct keys can leave no never-used bucket in the index.
    ctdb::table<Row,2> churn;
    for(int id=0;id<100;++id) {CHECK(churn.insert({id,id}));CHECK(churn.erase(id));}
    CHECK(!churn.contains(1000));
    CHECK(churn.insert({1000,7}));
    CHECK(churn.contains(1000));
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
