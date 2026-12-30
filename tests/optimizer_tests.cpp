#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <memory>
#include <string>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)
using Items=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL, label TEXT NOT NULL)",8192>;
using Copy=ctdb::sql::create_table<"CREATE TABLE copies (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL, label TEXT NOT NULL)",8192>;
using Schema=ctdb::sql::catalog<Items,Copy>;
template<ctdb::sql::fixed_string SQL> using S=ctdb::sql::statement<SQL,Schema>;
using One=S<"INSERT INTO items VALUES ($1,$2,$3)">;
using Many=S<"UPDATE items SET amount=amount+1">;
using Point=S<"UPDATE items SET amount=amount+1 WHERE id=$1 RETURNING *">;
using Aggregate=S<"SELECT COUNT(*) AS n FROM items">;
using Page=S<"SELECT id,amount FROM items ORDER BY amount,id LIMIT 1">;
using Disjoint=S<"WITH changed AS (UPDATE items SET amount=amount+1 RETURNING *) INSERT INTO copies SELECT * FROM changed">;
using Upsert=S<"INSERT INTO items VALUES ($1,$2,$3) ON CONFLICT(id) DO UPDATE SET amount=excluded.amount">;
using ZeroUpsert=S<"INSERT INTO items SELECT * FROM copies LIMIT 0 ON CONFLICT(id) DO UPDATE SET amount=excluded.amount">;
static_assert(std::is_empty_v<decltype(std::declval<Many::workspace<128>>().touched)>);
static_assert(std::is_empty_v<decltype(std::declval<Disjoint::workspace<128>>().touched)>);
static_assert(!std::is_empty_v<decltype(std::declval<Upsert::workspace<128>>().touched)>);
static_assert(sizeof(One::workspace<128>)==sizeof(One::workspace<1>));
static_assert(sizeof(Point::workspace<128>)==sizeof(Point::workspace<1>));
static_assert(sizeof(Aggregate::workspace<128>)==sizeof(Aggregate::workspace<1>));
static_assert(sizeof(Page::workspace<128>)==sizeof(Page::workspace<1>));
using Q=ctdb::sql::query<"SELECT id,amount,label FROM items ORDER BY amount DESC,id ASC LIMIT $1 OFFSET $2",ctdb::sql::catalog<Items>>;
int main(){
    {
        ctdb::sql::mutation_detail::touched_rows<4096> tracking;
        for(std::uint64_t key=0;key<4096;++key)CHECK(tracking.touch(key%3,key*97));
        CHECK(tracking.touch(0,UINT64_MAX).error()==ctdb::error::workspace_exhausted);
        for(std::uint64_t key=0;key<4096;++key)CHECK(tracking.affected_here(key%3,key*97));
        tracking.set_stage(1);CHECK(tracking.touch(0,0).error()==ctdb::error::overlapping_mutation);
        tracking.clear();CHECK(!tracking.affected_here(0,0));CHECK(tracking.touch(0,0));
    }
    // Prefix ownership: copies and assignments never read/write inactive tails.
    {
        ctdb::detail::text<8192> text,copy;
        text.bytes.fill('x');copy.bytes.fill('y');text.assign("short");copy=text;
        CHECK(copy.view()=="short" && copy.bytes[5]=='y' && copy.bytes.back()=='y');
        text.assign("");copy=text;CHECK(copy.view().empty() && copy.bytes[5]=='y');
        copy=copy;CHECK(copy.view().empty());
    }
    auto table=std::make_unique<ctdb::table<Items::row_type,128>>();
    std::string long_text(8192,'q');
    for(int i=0;i<100;++i)CHECK(table->insert({i,(i*37)%11,i==0?std::string_view(long_text):std::string_view("short")}));
    std::array<int,100> expected{};
    for(int i=0;i<100;++i)expected[i]=i;
    std::ranges::sort(expected,[](int a,int b){const int x=(a*37)%11,y=(b*37)%11;return x!=y?x>y:a<b;});
    auto db=ctdb::sql::bind<ctdb::sql::catalog<Items>>(*table);
    std::array<Q::workspace_type,128> scratch{};
    {
        allocation_probe::scope allocations;
        for(std::int64_t limit:{0,1,2,17,100})for(std::int64_t offset:{0,1,13,99,100}){
            std::size_t seen{};
            const auto capacity=std::min<std::size_t>(limit+offset,scratch.size());
            CHECK(Q{}.execute(db,{.p1=limit,.p2=offset},[&](auto const& row){
                CHECK(row.id==expected[offset+seen]);++seen;
                CHECK(table->replace(row.id,{row.id,row.amount,row.label}).error()==ctdb::error::readers_active);
            },std::span(scratch).first(capacity)));
            CHECK(seen==static_cast<std::size_t>(std::min<std::int64_t>(limit,std::max<std::int64_t>(0,100-offset))));
        }
        CHECK(Q{}.execute(db,{.p1=INT64_MAX,.p2=INT64_MAX},[](auto){CHECK(false);},scratch));
        auto failed=Q{}.execute(db,{.p1=2,.p2=1},[](auto){CHECK(false);},std::span(scratch).first(2));
        CHECK(!failed && failed.error()==ctdb::error::workspace_exhausted);
        // Direct self-aliasing replacement keeps the live text unchanged.
        Items::row_type borrowed{};CHECK(table->with_key(0,[&](auto row){borrowed=row;}));
        CHECK(table->replace(0,borrowed));CHECK(table->with_key(0,[&](auto row){CHECK(row.label==long_text);}));
        CHECK(table->replace(0,{0,0,""}));CHECK(table->with_key(0,[](auto row){CHECK(row.label.empty());}));
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    char dir[]="/dev/shm/ctdb-optimizer-XXXXXX";CHECK(::mkdtemp(dir));const auto path=std::string(dir)+"/wal";
    auto engine=std::make_unique<ctdb::transactional_database<Schema,32768,8,8>>();CHECK(engine->create(path));
    One::workspace<128> one;CHECK(One{}.execute(*engine,{.p1=1,.p2=3,.p3="first"},one,[](auto){CHECK(false);}));
    ZeroUpsert::workspace<1> zero;CHECK(ZeroUpsert{}.execute(*engine,{},zero,[](auto){CHECK(false);}));
    using Two=S<"INSERT INTO items VALUES (2,2,'second'),(3,3,'third')">;
    Two::workspace<1> tiny;const auto failed=Two{}.execute(*engine,{},tiny,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::workspace_exhausted);CHECK(engine->get_table<"items">().size()==1);
    Disjoint::workspace<8> disjoint;CHECK(Disjoint{}.execute(*engine,{},disjoint,[](auto){CHECK(false);}));
    CHECK(engine->get_table<"copies">().with_key(1,[](auto row){CHECK(row.amount==4 && row.label=="first");}));
    CHECK(engine->compact());CHECK(engine->close());CHECK(engine->open(path));CHECK(engine->get_table<"copies">().size()==1);
    CHECK(engine->close());CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(dir)==0);
}
