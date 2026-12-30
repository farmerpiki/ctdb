#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do { if(!(__VA_ARGS__)) {std::println(stderr,"cast line {}: {}",__LINE__,#__VA_ARGS__);std::abort();} } while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n BIGINT,s SMALLINT,flag BOOLEAN)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
using Narrow=Q<"SELECT n::smallint AS v FROM t">;
using Wide=Q<"SELECT CAST(s AS BIGINT) AS v FROM t">;
using Param=Q<"SELECT CAST($1 AS SMALLINT)::bigint AS v FROM t WHERE id=1">;
static_assert(std::same_as<decltype(Narrow::result_type::v),std::optional<std::int16_t>>);
static_assert(std::same_as<decltype(Wide::result_type::v),std::optional<std::int64_t>>);
static_assert(std::same_as<decltype(Param::parameters::p1),std::optional<std::int16_t>>);
static_assert(Narrow::requires_checked_execution);
static_assert(!Wide::requires_checked_execution);
template<class Query,class DB,class Callback>auto run(DB& db,Callback output,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,16> work;
    return Query{}.execute(db.view(),params,output,work);
}
template<class Query,class DB>void fails(DB& db) {
    auto const result=run<Query>(db,[](auto){CHECK(false);});
    CHECK(!result && result.error()==ctdb::error::numeric_overflow);
}
int main() {
    ctdb::database<C,16> db;
    CHECK(db.insert<"t">({1,32767,2,true}));
    CHECK(db.insert<"t">({2,32768,3,false}));
    CHECK(db.insert<"t">({3,{}, {}, {}}));
    char directory[]="/dev/shm/ctdb-casts-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        fails<Narrow>(db);
        CHECK(run<Wide>(db,[](auto row){if(row.v)CHECK(*row.v==2 || *row.v==3);}));
        CHECK(run<Param>(db,[](auto row){CHECK(row.v==-7);},{.p1=-7}));
        CHECK(run<Q<"SELECT CAST(NULL AS INTEGER) AS v FROM t">>(db,[](auto row){CHECK(!row.v);}));
        CHECK(run<Q<"SELECT flag::integer::boolean AS v FROM t WHERE id=1">>(db,[](auto row){CHECK(row.v==true);}));
        CHECK(run<Q<"SELECT 2::boolean AS v FROM t WHERE id=1">>(db,[](auto row){CHECK(row.v);}));
        fails<Q<"SELECT -32768::smallint AS v FROM t">>(db);
        CHECK(run<Q<"SELECT (-32768)::smallint AS v FROM t">>(db,[](auto row){CHECK(row.v==-32768);}));
        fails<Q<"SELECT (2147483647+1)::bigint AS v FROM t">>(db);
        CHECK(run<Q<"SELECT 2147483647::bigint+1 AS v FROM t">>(db,[](auto row){CHECK(row.v==2147483648LL);}));
        CHECK(run<Q<"SELECT CASE WHEN n<32768 THEN n::smallint ELSE NULL END AS v FROM t">>(db,[](auto row){if(row.v)CHECK(*row.v==32767);}));
        using Different=Q<"SELECT SUM(n::smallint)+SUM(n::integer) AS v FROM t WHERE id=1">;
        static_assert(Different::plan.reduction_count==2);
        CHECK(run<Different>(db,[](auto row){CHECK(row.v==65534);}));
        CHECK(run<Q<"SELECT SUM(s::integer)::smallint AS v FROM t">>(db,[](auto row){CHECK(row.v==5);}));
        CHECK(run<Q<"SELECT s::integer AS v FROM t GROUP BY s::integer HAVING SUM(s)::bigint>0 ORDER BY s::integer">>(db,[](auto row){CHECK(row.v==2 || row.v==3);}));
        CHECK(run<Q<"SELECT a.s::bigint AS v FROM t a JOIN t b ON a.id=b.id WHERE b.n::integer=32767">>(db,[](auto row){CHECK(row.v==2);}));
        ctdb::transactional_database<C,8192,16> wal;
        CHECK(wal.create(path.data()));CHECK(wal.begin());
        CHECK(wal.insert<"t">({1,2,0,true}));CHECK(wal.insert<"t">({2,32768,0,false}));CHECK(wal.commit());
        using Bad=S<"UPDATE t SET s=n::smallint RETURNING id">;
        Bad::workspace<16> work;
        auto result=Bad{}.execute(wal,{},work,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==ctdb::error::numeric_overflow);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.s==0);}));
        using Good=S<"WITH changed AS (UPDATE t SET s=CAST(n AS SMALLINT) WHERE id=1 RETURNING s::bigint AS v) SELECT v::integer AS v FROM changed">;
        Good::workspace<16> good;
        CHECK(Good{}.execute(wal,{},good,[](auto row){CHECK(row.v==2);}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.s==2);}));CHECK(wal.close());
    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
