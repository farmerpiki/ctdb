#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"arithmetic line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,d INTEGER,s SMALLINT NOT NULL,b BIGINT NOT NULL)">;
using C=ctdb::sql::catalog<T>;
using DB=ctdb::database<C,16>;
using WAL=ctdb::transactional_database<C,8192,16>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Engine>void seed(Engine& db) {
    CHECK(db.template insert<"t">({1,-7,3,-7,-7}));
    CHECK(db.template insert<"t">({2,7,-3,7,7}));
    CHECK(db.template insert<"t">({3,{},0,-2,-2}));
    CHECK(db.template insert<"t">({4,8,2,8,8}));
}
template<ctdb::sql::fixed_string SQL>void compare(DB& db,bool script,char const* name) {
    std::println("{}CASE {}",script?"\\echo ":"",name);
    if(script)std::println("{};",SQL.view());
    else {
        using Query=Q<SQL>;std::array<typename Query::workspace_type,16> work;
        CHECK(Query{}.execute(db.view(),[](auto row){
            auto const& v=row.v;
            if constexpr(ctdb::detail::nullable_type(^^std::remove_cvref_t<decltype(v)>)) {
                if(v)std::println("{}",*v);else std::println("");
            } else std::println("{}",v);
        },work));
    }
}
void comparisons(DB& db,bool script) {
    if(script)std::println("{}; INSERT INTO t VALUES(1,-7,3,-7,-7),(2,7,-3,7,7),(3,NULL,0,-2,-2),(4,8,2,8,8);",T::sql_text);
    compare<"SELECT n/d AS v FROM t ORDER BY id">(db,script,"ordered_division");
    compare<"SELECT n%d AS v FROM t ORDER BY id">(db,script,"ordered_remainder");
    compare<"SELECT +n AS v FROM t ORDER BY id">(db,script,"ordered_positive");
    compare<"SELECT -(n+1) AS v FROM t ORDER BY id">(db,script,"ordered_negation");
    compare<"SELECT ABS(n) AS v FROM t ORDER BY id">(db,script,"ordered_abs");
    compare<"SELECT 11/3*2+11%3 AS v FROM t WHERE id=1">(db,script,"precedence");
    compare<"SELECT ABS(a.n)/b.d AS v FROM t a JOIN t b ON a.id=b.id WHERE b.d<>0 ORDER BY a.id">(db,script,"ordered_join");
    compare<"SELECT SUM(ABS(n)%3) FILTER(WHERE n/d<0) AS v FROM t">(db,script,"aggregate_filter");
    compare<"SELECT COUNT(*) AS v FROM t GROUP BY ABS(n)%3 HAVING ABS(SUM(n))/2>0 ORDER BY ABS(n)%3">(db,script,"ordered_grouped");
    compare<"SELECT CASE WHEN d=0 THEN 42 ELSE ABS(n/d) END AS v FROM t ORDER BY id">(db,script,"ordered_case");
    compare<"SELECT COALESCE(n,1/d) AS v FROM t WHERE d<>0 ORDER BY id">(db,script,"ordered_coalesce");
    compare<"SELECT -(-n) AS v FROM t WHERE ABS(n)%2=1 ORDER BY n/d,id">(db,script,"ordered_where_sort");
    compare<"SELECT -2147483648 % -1 AS v FROM t WHERE id=1">(db,script,"minimum_int_remainder");
    compare<"SELECT -9223372036854775808 % -1 AS v FROM t WHERE id=1">(db,script,"minimum_bigint_remainder");
    compare<"SELECT s/s AS v FROM t ORDER BY id">(db,script,"ordered_smallint_division");
    compare<"SELECT ABS(-s) AS v FROM t ORDER BY id">(db,script,"ordered_smallint_unary");
}
template<ctdb::sql::fixed_string SQL>void fails(DB const& db,ctdb::error expected) {
    using Query=Q<SQL>;std::array<typename Query::workspace_type,16> work;
    auto result=Query{}.execute(db.view(),[](auto){CHECK(false);},work);
    CHECK(!result && result.error()==expected);
}
void checks(DB& db) {
    using Positive=Q<"SELECT +s AS v FROM t">;
    static_assert(!Positive::plan.checked_expressions);
    using Width=Q<"SELECT s/s AS q,s%s AS r,-s AS negative,+s AS positive,ABS(s) AS magnitude FROM t WHERE id=1">;
    static_assert(std::same_as<decltype(Width::result_type::q),std::int16_t>);
    static_assert(std::same_as<decltype(Width::result_type::r),std::int16_t>);
    static_assert(std::same_as<decltype(Width::result_type::negative),std::int16_t>);
    static_assert(std::same_as<decltype(Width::result_type::positive),std::int16_t>);
    static_assert(std::same_as<decltype(Width::result_type::magnitude),std::int16_t>);
    CHECK(Width{}.execute(db.view(),[](auto r){CHECK(r.q==1 && r.r==0 && r.negative==7 && r.positive==-7 && r.magnitude==7);}));
    using Params=Q<"SELECT ABS(-$1)/d+$2%n AS v FROM t WHERE id=1">;
    CHECK(Params{}.execute(db.view(),{7,10},[](auto r){CHECK(r.v==5);}));
    CHECK(Params{}.execute(db.view(),{std::nullopt,10},[](auto r){CHECK(!r.v);}));
    using Numeric=Q<"SELECT ABS(-SUM(b)) AS magnitude,-SUM(b) AS negative FROM t">;
    CHECK(Numeric{}.execute(db.view(),[](auto r){CHECK(r.magnitude==6 && r.negative==-6);}));
    fails<"SELECT id/d AS v FROM t">(db,ctdb::error::division_by_zero);
    fails<"SELECT id%d AS v FROM t">(db,ctdb::error::division_by_zero);
    fails<"SELECT id FROM t WHERE id/d>0">(db,ctdb::error::division_by_zero);
    fails<"SELECT SUM(id/d) AS v FROM t">(db,ctdb::error::division_by_zero);
    fails<"SELECT COUNT(*) AS v FROM t HAVING COUNT(*)/0>0">(db,ctdb::error::division_by_zero);
    fails<"SELECT -2147483648 / -1 AS v FROM t">(db,ctdb::error::numeric_overflow);
    fails<"SELECT -9223372036854775808 / -1 AS v FROM t">(db,ctdb::error::numeric_overflow);
    fails<"SELECT ABS(-2147483648) AS v FROM t">(db,ctdb::error::numeric_overflow);
    fails<"SELECT -(-9223372036854775808) AS v FROM t">(db,ctdb::error::numeric_overflow);
    fails<"SELECT COALESCE(ABS(-2147483648),9223372036854775807) AS v FROM t">(db,ctdb::error::numeric_overflow);
    using Remainder=Q<"SELECT -2147483648 % -1 AS a,-9223372036854775808 % -1 AS b FROM t WHERE id=1">;
    CHECK(Remainder{}.execute(db.view(),[](auto r){CHECK(r.a==0 && r.b==0);}));
    using Lazy=Q<"SELECT COALESCE(n,id/d) AS a,CASE WHEN d=0 THEN NULL ELSE id/d END AS b FROM t WHERE id=1">;
    CHECK(Lazy{}.execute(db.view(),[](auto r){CHECK(r.a==-7 && r.b==0);}));
    using NoRows=Q<"SELECT id/d AS v FROM t LIMIT 0">;
    CHECK(NoRows{}.execute(db.view(),[](auto){CHECK(false);}));
    CHECK(db.insert<"t">({5,1,-1,std::numeric_limits<std::int16_t>::min(),0}));
    fails<"SELECT ABS(s) AS v FROM t">(db,ctdb::error::numeric_overflow);
    fails<"SELECT -s AS v FROM t">(db,ctdb::error::numeric_overflow);
    using SmallDiv=Q<"SELECT s/$1 AS v FROM t WHERE id=5">;
    auto const overflow=SmallDiv{}.execute(db.view(),{-1},[](auto){CHECK(false);});
    CHECK(!overflow && overflow.error()==ctdb::error::numeric_overflow);
    using SmallMod=Q<"SELECT s%$1 AS v FROM t WHERE id=5">;
    CHECK(SmallMod{}.execute(db.view(),{-1},[](auto r){CHECK(r.v==0);}));
    fails<"SELECT s/0 AS v FROM t ORDER BY ABS(n)">(db,ctdb::error::division_by_zero);
}
template<class Statement>void execute(WAL& db,auto action) {
    typename Statement::template workspace<16> work;
    CHECK(Statement{}.execute(db,{},work,action));
}
void transactions(char const* path) {
    WAL db;CHECK(db.create(path));CHECK(db.begin());seed(db);CHECK(db.commit());
    execute<S<"UPDATE t SET n=ABS(n)/2 WHERE id=1 RETURNING n%2 AS v">>(db,[](auto r){CHECK(r.v==1);} );
    execute<S<"INSERT INTO t VALUES(5,ABS(17)/3,17%3,2,-8) RETURNING n,d">>(db,[](auto r){CHECK(r.n==5 && r.d==2);} );
    execute<S<"INSERT INTO t VALUES(5,9,2,2,8) ON CONFLICT(id) DO UPDATE SET n=ABS(-excluded.n)/excluded.d RETURNING n">>(db,[](auto r){CHECK(r.n==4);} );
    execute<S<"WITH changed AS(UPDATE t SET n=-n WHERE id=5 RETURNING id,ABS(n)%3 AS v) SELECT v/2 AS v FROM changed">>(db,[](auto r){CHECK(r.v==0);} );
    using Bad=S<"UPDATE t SET n=99 RETURNING id/d AS v">;
    Bad::workspace<16> work;auto const failed=Bad{}.execute(db,{},work,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
    CHECK(db.get_table<"t">().with_key(1,[](auto r){CHECK(r.n==3);}));
    using Remove=S<"DELETE FROM t RETURNING 1/(id-3) AS v">;
    Remove::workspace<16> removed;auto const failed_delete=Remove{}.execute(db,{},removed,[](auto){CHECK(false);});
    CHECK(!failed_delete && failed_delete.error().record==ctdb::error::division_by_zero);
    CHECK(db.get_table<"t">().size()==5);
    using Atomic=S<"WITH changed AS(UPDATE t SET n=77 WHERE id=1 RETURNING id) UPDATE t SET n=1/(id-3) WHERE id=3 RETURNING n">;
    Atomic::workspace<16> atomic;
    auto const failed_cte=Atomic{}.execute(db,{},atomic,[](auto){CHECK(false);});
    CHECK(!failed_cte && failed_cte.error().record==ctdb::error::division_by_zero);
    CHECK(db.get_table<"t">().with_key(1,[](auto r){CHECK(r.n==3);}));
    using BadInsert=S<"INSERT INTO t VALUES(6,1/0,1,1,1) RETURNING id">;
    BadInsert::workspace<16> insertion;
    auto const failed_insert=BadInsert{}.execute(db,{},insertion,[](auto){CHECK(false);});
    CHECK(!failed_insert && failed_insert.error().record==ctdb::error::division_by_zero);
    CHECK(!db.get_table<"t">().contains(6));
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));
    CHECK(db.get_table<"t">().with_key(5,[](auto r){CHECK(r.n==-4);}));CHECK(db.close());
}
int main(int argc,char**argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    DB db;seed(db);
    if(argc==2){comparisons(db,script);return 0;}
    char directory[]="/dev/shm/ctdb-arithmetic-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {allocation_probe::scope scope;checks(db);transactions(path.data());}
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
