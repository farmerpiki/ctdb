#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"integer operations line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER,b BIGINT,s SMALLINT,n INTEGER)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,32> work;
    return Query{}.execute(db.view(),params,out,work);
}
using Mask=Q<"SELECT a & $1 AS v FROM t">;
using Shift=Q<"SELECT s << $1 AS v FROM t">;
static_assert(!Mask::requires_checked_execution);
static_assert(Shift::requires_checked_execution);
static_assert(std::same_as<decltype(Shift::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Shift::result_type::v),std::optional<std::int16_t>>);
static_assert(std::same_as<decltype(Q<"SELECT gcd(s::integer,s) AS v FROM t">::result_type::v),std::optional<std::int32_t>>);
using enum ctdb::detail::integer_operation;
static_assert(ctdb::detail::integer_value<shift_left>(std::int32_t{-1},31)==std::numeric_limits<std::int32_t>::min());
static_assert(ctdb::detail::integer_value<shift_right>(std::int64_t{-9},2)==-3);
static_assert(ctdb::detail::integer_value<gcd>(std::numeric_limits<std::int64_t>::min(),std::int64_t{2})==2);
static_assert(ctdb::detail::integer_value<lcm>(std::numeric_limits<std::int64_t>::min(),std::int64_t{0})==0);
static_assert(ctdb::detail::integer_value<gcd>(std::numeric_limits<std::int16_t>::min(),std::int16_t{2})==2);
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,6,10,3,1}));CHECK(db.template insert<"t">({2,-9,-15,-7,2}));
    CHECK(db.template insert<"t">({3,0,0,0,0}));CHECK(db.template insert<"t">({4,{}, {}, {}, {}}));
}
int main(int argc,char** argv) {
    ctdb::database<C,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES(1,6,10,3,1),(2,-9,-15,-7,2),(3,0,0,0,0),(4,NULL,NULL,NULL,NULL);",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto row) {
                if constexpr(ctdb::detail::nullable_type(^^decltype(row.v))) {if(row.v)std::println("{}",*row.v);else std::println("");}
                else std::println("{}",row.v);
            }));
        };
        compare.template operator()<"SELECT a & b AS v FROM t ORDER BY id">("ordered_and");
        compare.template operator()<"SELECT a | b AS v FROM t ORDER BY id">("ordered_or");
        compare.template operator()<"SELECT a # b AS v FROM t ORDER BY id">("ordered_xor");
        compare.template operator()<"SELECT ~s AS v FROM t ORDER BY id">("ordered_not");
        compare.template operator()<"SELECT s << n AS v FROM t ORDER BY id">("ordered_small_shift");
        compare.template operator()<"SELECT b >> n AS v FROM t ORDER BY id">("ordered_signed_shift");
        compare.template operator()<"SELECT gcd(a,b) AS v FROM t ORDER BY id">("ordered_gcd");
        compare.template operator()<"SELECT lcm(a,b) AS v FROM t ORDER BY id">("ordered_lcm");
        compare.template operator()<"SELECT ~1+2 AS v FROM t WHERE id=1">("prefix_precedence");
        compare.template operator()<"SELECT 1 + ~2 + 3 AS v FROM t WHERE id=1">("nested_prefix");
        compare.template operator()<"SELECT 1 | 2 & 4 AS v FROM t WHERE id=1">("binary_precedence");
        compare.template operator()<"SELECT 1 << 2+1 AS v FROM t WHERE id=1">("shift_precedence");
        compare.template operator()<"SELECT ~ ~1 AS v FROM t WHERE id=1">("double_not");
        compare.template operator()<"SELECT a & -1 AS v FROM t ORDER BY id">("ordered_negative_mask");
        compare.template operator()<"SELECT (-1)::smallint << 16 AS v FROM t WHERE id=1">("promoted_small_shift");
        compare.template operator()<"SELECT (-1)::bigint << 63 AS v FROM t WHERE id=1">("sign_bit");
        compare.template operator()<"SELECT (-1)::smallint >> 31 AS v FROM t WHERE id=1">("small_sign_extend");
        compare.template operator()<"SELECT COUNT(DISTINCT a & 3) AS v FROM t">("distinct_mask");
        compare.template operator()<"SELECT SUM(a & 3)+SUM(a | 3)+SUM(a # 3) AS v FROM t">("aggregate_identity");
        compare.template operator()<"SELECT a & 1 AS v FROM t GROUP BY a & 1 HAVING COUNT(*)>0 ORDER BY v">("ordered_groups");
        compare.template operator()<"SELECT a AS v FROM t WHERE a & 2 = 2 ORDER BY id">("ordered_filter");
        compare.template operator()<"SELECT x.a AS v FROM t x JOIN t y ON (x.a & 3)=(y.a & 3) ORDER BY x.id,y.id">("ordered_join");
        compare.template operator()<"SELECT CASE WHEN n=0 THEN NULL ELSE lcm(a,b) END AS v FROM t ORDER BY id">("ordered_case");
        compare.template operator()<"SELECT NULL << 2 AS v FROM t WHERE id=1">("null_left");
        compare.template operator()<"SELECT 1 << NULL AS v FROM t WHERE id=1">("null_right");
        compare.template operator()<"SELECT gcd(s::integer,s) AS v FROM t ORDER BY id">("ordered_small_gcd");
        compare.template operator()<"SELECT s & 1 AS v FROM t ORDER BY id">("ordered_mask_promotion");
        compare.template operator()<"SELECT NULL & a AS v FROM t ORDER BY id">("ordered_null_mask");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-integer-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        CHECK(run<Mask>(db,[](auto row){if(row.v)CHECK(row.v==2 || row.v==3 || row.v==0);},{.p1=3}));
        CHECK(run<Shift>(db,[](auto row){if(row.v)CHECK(row.v==6 || row.v==-14 || row.v==0);},{.p1=1}));
        for(auto count:{-1,32,64}) {
            auto invalid=run<Shift>(db,[](auto){CHECK(false);},{.p1=count});
            CHECK(!invalid && invalid.error()==ctdb::error::invalid_parameter);
        }
        auto null_error=run<Q<"SELECT NULL & (1/(id-1)) AS v FROM t">>(db,[](auto){CHECK(false);});
        CHECK(!null_error && null_error.error()==ctdb::error::division_by_zero);
        auto overflow=run<Q<"SELECT lcm(2147483647,2147483646) AS v FROM t">>(db,[](auto){CHECK(false);});
        CHECK(!overflow && overflow.error()==ctdb::error::numeric_overflow);
        CHECK(run<Q<"SELECT gcd((-2147483648),2) AS v FROM t">>(db,[](auto row){CHECK(row.v==2);}));
        ctdb::transactional_database<C,16384,16> wal;CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
        using Good=S<"WITH changed AS (UPDATE t SET a=a | 8 WHERE id=1 RETURNING a) SELECT a & 7 AS v FROM changed">;
        Good::workspace<32> good;CHECK(Good{}.execute(wal,{},good,[](auto row){CHECK(row.v==6);}));
        using Bad=S<"UPDATE t SET a=a << (id*11) RETURNING id">;
        Bad::workspace<32> bad;auto failed=Bad{}.execute(wal,{},bad,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::invalid_parameter);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.a==14);}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.a==14);}));CHECK(wal.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
