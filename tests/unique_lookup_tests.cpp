#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"lookup line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<R"(CREATE TABLE t(id INTEGER PRIMARY KEY,email VARCHAR(4) UNIQUE,
    region INTEGER,tag CHAR(3),score INTEGER NOT NULL,UNIQUE NULLS NOT DISTINCT(region,tag)))",32>;
using C=ctdb::sql::catalog<T>;
using Row=T::row_type;
using Table=ctdb::table<Row,16>;
struct Indexed:Table {
    mutable unsigned scans{},lookups{};
    template<std::meta::info... Fields,class F> bool with_unique(Row const& row,F&& f) const {
        ++lookups;return Table::with_unique<Fields...>(row,std::forward<F>(f));
    }
    template<class F> bool for_each_while(F&& f) const {
        ++scans;return Table::for_each_while(std::forward<F>(f));
    }
};
struct Scan {
    using row_type=Row;Table const& table;
    template<class F> bool for_each_while(F&& f) const {return table.for_each_while(std::forward<F>(f));}
    template<class F> void read_scope(F&& f) const {table.read_scope(std::forward<F>(f));}
};
// An adapter's rows need not obey the storage constraints on its reflected type.
struct Repeated {
    using row_type=Row;
    Row value;
    template<class F> bool for_each_while(F&& f) const {return f(value) && f(value);}
    template<class F> void read_scope(F&& f) const {f();}
};
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Email=Q<"SELECT id FROM t WHERE email=$1 AND (score>0 OR score=-1)">;
using Composite=Q<"SELECT id FROM t WHERE tag=$1 AND region=$2">;
using Null=Q<"SELECT id FROM t WHERE region IS NULL AND tag IS NULL">;
using Partial=Q<"SELECT id FROM t WHERE region=$1">;
using Or=Q<"SELECT id FROM t WHERE email=$1 OR region=1">;
using Not=Q<"SELECT id FROM t WHERE NOT (email=$1)">;
using Primary=Q<"SELECT id FROM t WHERE id=$1 AND email=$2">;
static_assert(Email::uses_unique_key_lookup && Composite::uses_unique_key_lookup && Null::uses_unique_key_lookup);
static_assert(!Partial::uses_unique_key_lookup && !Or::uses_unique_key_lookup && !Not::uses_unique_key_lookup);
static_assert(Primary::uses_primary_key_lookup && !Primary::uses_unique_key_lookup);
static_assert(Email::output_capacity(16,true)==1 && Email::output_capacity(16)==16);
using Right=Q<"SELECT a.id FROM t a RIGHT JOIN t b ON a.id=b.id WHERE a.email=$1">;
using Full=Q<"SELECT a.id FROM t a FULL JOIN t b ON a.id=b.id WHERE a.email=$1">;
static_assert(!Right::uses_unique_key_lookup && !Full::uses_unique_key_lookup);
template<class Query> void compare(Indexed& table,typename Query::parameters params,unsigned expected,bool indexed=true) {
    auto const before=table.scans;
    std::array<int,16> actual{},reference{};std::size_t a{},b{};
    Scan scan{table};
    CHECK(Query{}.execute(ctdb::sql::bind<C>(table),params,[&](auto row){actual[a++]=row.id;}));
    CHECK(Query{}.execute(ctdb::sql::bind<C>(scan),params,[&](auto row){reference[b++]=row.id;}));
    CHECK(a==expected && a==b && actual==reference);
    CHECK(table.scans==before+(indexed?0:1));
}
template<ctdb::sql::fixed_string SQL,bool IndexedJoin=true> void compare_join(Indexed& table) {
    using Query=Q<SQL>;
    static_assert(Query::uses_unique_key_join==IndexedJoin);
    using Pair=std::pair<std::optional<int>,std::optional<int>>;
    std::vector<Pair> actual,reference;
    Scan scan{table};
    CHECK(Query{}.execute(ctdb::sql::bind<C>(table),[&](auto row){actual.emplace_back(row.aid,row.bid);}));
    CHECK(Query{}.execute(ctdb::sql::bind<C>(scan),[&](auto row){reference.emplace_back(row.aid,row.bid);}));
    std::ranges::sort(actual);std::ranges::sort(reference);CHECK(actual==reference);
}
void joins() {
    Indexed table;
    CHECK(table.insert({1,"a",1,"x",1}));CHECK(table.insert({2,"b",2,"y",2}));
    CHECK(table.insert({3,{},{},{},3}));CHECK(table.insert({4,{},3,"z",4}));
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a JOIN t b ON a.email=b.email">(table);
    CHECK(table.lookups==2 && table.scans==1);
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a LEFT JOIN t b ON b.tag=a.tag AND a.region=b.region AND a.score<b.score">(table);
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a RIGHT JOIN t b ON b.tag=a.tag AND a.region=b.region">(table);
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a FULL JOIN t b ON b.tag=a.tag AND a.region=b.region AND a.score<b.score">(table);
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a JOIN t b ON a.region=b.region",false>(table);
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a JOIN t b ON a.email=b.email OR a.region=b.region",false>(table);
    // An annotated row type on a materialized adapter does not guarantee uniqueness.
    Repeated repeated{{9,"a",1,"x",1}};
    using Duplicate=Q<"SELECT a.id AS aid,b.id AS bid FROM t a JOIN t b ON a.email=b.email">;
    unsigned count{};CHECK(Duplicate{}.execute(ctdb::sql::bind<C>(repeated),[&](auto){++count;}));CHECK(count==4);
    using Mixed=ctdb::sql::create_table<"CREATE TABLE mixed(id INTEGER PRIMARY KEY,tag VARCHAR(3) UNIQUE,region BIGINT UNIQUE)",32>;
    using MC=ctdb::sql::catalog<T,Mixed>;
    using TextJoin=ctdb::sql::query<"SELECT a.id AS aid,b.id AS bid FROM t a JOIN mixed b ON a.tag=b.tag",MC>;
    using WideJoin=ctdb::sql::query<"SELECT a.id AS aid,b.id AS bid FROM t a JOIN mixed b ON a.region=b.region",MC>;
    static_assert(!TextJoin::uses_unique_key_join && !WideJoin::uses_unique_key_join);
    ctdb::table<Mixed::row_type,4> mixed;CHECK(mixed.insert({1,"x ",1}));
    count=0;CHECK(TextJoin{}.execute(ctdb::sql::bind<MC>(table,mixed),[&](auto){++count;}));CHECK(count==1);
    count=0;CHECK(WideJoin{}.execute(ctdb::sql::bind<MC>(table,mixed),[&](auto){++count;}));CHECK(count==1);
    CHECK(table.replace(1,{1,"new",1,"x",1}));
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a JOIN t b ON a.email=b.email">(table);
    CHECK(table.erase(2));
    compare_join<"SELECT a.id AS aid,b.id AS bid FROM t a FULL JOIN t b ON a.email=b.email">(table);
    allocation_probe::scope allocations;
    count=0;CHECK(Duplicate{}.execute(ctdb::sql::bind<C>(table),[&](auto){++count;}));CHECK(count==1);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
int main() {
    joins();
    char directory[]="/dev/shm/ctdb-unique-lookup-XXXXXX";CHECK(::mkdtemp(directory));
    auto const wal_path=std::string(directory)+"/wal",snapshot_path=std::string(directory)+"/snapshot";
    {
    allocation_probe::scope allocations;
    Indexed table;
    CHECK(table.insert({1,"abcd",1,"x",1}));CHECK(table.insert({2,"b",2,"y",2}));
    CHECK(table.insert({3,{},{},{},3}));CHECK(table.insert({4,{},3,"z",4}));
    compare<Email>(table,{.p1="abcd"},1);compare<Email>(table,{.p1="abcd "},0);
    compare<Email>(table,{.p1={}},0);compare<Composite>(table,{.p1="x   ",.p2=1},1);
    compare<Composite>(table,{.p1={},.p2=1},0);compare<Null>(table,{},1);
    compare<Q<"SELECT id FROM t WHERE region=4294967297 AND tag='x'">>(table,{},0);
    compare<Q<"SELECT id FROM t WHERE email='abcd' AND email='b'">>(table,{},0);
    compare<Q<"SELECT id FROM t WHERE email='abcd' AND score<0">>(table,{},0);
    compare<Partial>(table,{.p1=1},1,false);compare<Or>(table,{.p1="b"},2,false);
    compare<Not>(table,{.p1="b"},1,false);
    Repeated repeated{{9,"abcd",{},{},1}};
    unsigned repeated_count{};
    CHECK(Email{}.execute(ctdb::sql::bind<C>(repeated),{.p1="abcd"},[&](auto){++repeated_count;}));CHECK(repeated_count==2);
    repeated_count=0;CHECK(Null{}.execute(ctdb::sql::bind<C>(repeated),[&](auto){++repeated_count;}));CHECK(repeated_count==2);
    CHECK(table.lookups>0);
    CHECK(Email{}.execute(ctdb::sql::bind<C>(table),{.p1="abcd"},[&](auto){
        auto result=table.erase(1);CHECK(!result && result.error()==ctdb::error::readers_active);
    }));
    CHECK(table.replace(1,{1,"new",4,"q",1}));compare<Email>(table,{.p1="abcd"},0);compare<Email>(table,{.p1="new"},1);
    CHECK(table.erase(1));compare<Email>(table,{.p1="new"},0);
    using Stats=Q<"SELECT COUNT(*) AS n,SUM(score) AS total FROM t WHERE email=$1">;
    CHECK(Stats{}.execute(ctdb::sql::bind<C>(table),{.p1="absent"},[](auto row){CHECK(row.n==0 && !row.total);}));
    using DefaultNull=ctdb::sql::create_table<"CREATE TABLE d(id INTEGER PRIMARY KEY,n INTEGER UNIQUE)">;
    using D=ctdb::sql::catalog<DefaultNull>;
    using DN=ctdb::sql::query<"SELECT id FROM d WHERE n IS NULL",D>;
    static_assert(!DN::uses_unique_key_lookup);
    ctdb::table<DefaultNull::row_type,4> defaults;CHECK(defaults.insert({1,{}}));CHECK(defaults.insert({2,{}}));
    unsigned count{};CHECK(DN{}.execute(ctdb::sql::bind<D>(defaults),[&](auto){++count;}));CHECK(count==2);
    ctdb::transactional_database<C,8192,16> wal;
    CHECK(wal.create(wal_path));CHECK(wal.begin());
    CHECK(wal.insert<"t">({1,"abcd",1,"x",1}));CHECK(wal.insert<"t">({2,{},{},{},2}));CHECK(wal.commit());
    using Update=ctdb::sql::statement<"WITH changed AS (UPDATE t SET email='new',score=score+1 WHERE email='abcd' RETURNING id,score) SELECT id,score FROM changed",C>;
    Update::workspace<16> update;CHECK(Update{}.execute(wal,{},update,[](auto row){CHECK(row.id==1 && row.score==2);}));
    CHECK(Email{}.execute(wal.view(),{.p1="abcd"},[](auto){CHECK(false);}));
    CHECK(Email{}.execute(wal.view(),{.p1="new"},[](auto row){CHECK(row.id==1);}));
    using Erase=ctdb::sql::statement<"DELETE FROM t WHERE region IS NULL AND tag IS NULL RETURNING id",C>;
    Erase::workspace<16> erase;CHECK(Erase{}.execute(wal,{},erase,[](auto row){CHECK(row.id==2);}));
    CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(wal_path));
    count=0;CHECK(Email{}.execute(wal.view(),{.p1="new"},[&](auto row){++count;CHECK(row.id==1);}));CHECK(count==1);CHECK(wal.close());
    ctdb::persistent_database<C,16> snapshot,restored;CHECK(snapshot.insert<"t">({1,"a",1,"x",1}));
    CHECK(snapshot.checkpoint(snapshot_path));CHECK(restored.restore(snapshot_path));
    count=0;CHECK(Email{}.execute(restored.view(),{.p1="a"},[&](auto row){++count;CHECK(row.id==1);}));CHECK(count==1);
    using Page=Q<"SELECT id FROM t WHERE email='b' ORDER BY score LIMIT 1 OFFSET 1">;
    std::array<Page::workspace_type,1> scratch{};
    CHECK(Page{}.execute(ctdb::sql::bind<C>(table),[](auto){CHECK(false);},scratch));
    using B=ctdb::sql::create_table<"CREATE TABLE b(id INTEGER PRIMARY KEY,flag BOOLEAN UNIQUE,n SMALLINT UNIQUE)">;
    using BC=ctdb::sql::catalog<B>;
    ctdb::table<B::row_type,4> booleans;CHECK(booleans.insert({1,true,1}));
    using BQ=ctdb::sql::query<"SELECT id FROM b WHERE flag=TRUE",BC>;
    using Wide=ctdb::sql::query<"SELECT id FROM b WHERE n=65537",BC>;
    static_assert(BQ::uses_unique_key_lookup && Wide::uses_unique_key_lookup);
    count=0;CHECK(BQ{}.execute(ctdb::sql::bind<BC>(booleans),[&](auto row){++count;CHECK(row.id==1);}));CHECK(count==1);
    CHECK(Wide{}.execute(ctdb::sql::bind<BC>(booleans),[](auto){CHECK(false);}));
    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(wal_path.c_str())==0);CHECK(::unlink(snapshot_path.c_str())==0);CHECK(::rmdir(directory)==0);
}
