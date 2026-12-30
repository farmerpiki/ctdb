#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"pagination line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
using Dynamic=Q<"SELECT id AS v FROM t ORDER BY id LIMIT ($1+1) OFFSET ($2*2)">;
static_assert(!Dynamic::plan.checked_expressions);
static_assert(Dynamic::requires_checked_execution && Dynamic::scratch_capacity(16)==16 && Dynamic::output_capacity(16)==16);
static_assert(std::same_as<decltype(Dynamic::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Q<"SELECT -(-2147483648) AS v">::result_type::v),std::int64_t>);
using Literal=Q<"SELECT id FROM t ORDER BY id LIMIT (+2) OFFSET 1">;
static_assert(Literal::output_capacity(16)==2 && Literal::scratch_capacity(16)==3);
using Wide=Q<"SELECT id FROM t ORDER BY id LIMIT ($1::bigint+1)">;
static_assert(std::same_as<decltype(Wide::parameters::p1),std::optional<std::int64_t>>);
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,16> work;
    return Query{}.execute(db.view(),params,out,work);
}
template<class DB>void seed(DB& db) {
    for(std::int32_t id=1;id<=8;++id)CHECK(db.template insert<"t">({id,id/3}));
}
template<class Table>struct CountedScan {
    using row_type=typename Table::row_type;
    Table const& table;
    mutable std::size_t scans{},rows{};
    template<class F>bool for_each_while(F&& action) const {
        ++scans;
        return table.for_each_while([&](auto const& row){++rows;return std::invoke(action,row);});
    }
    template<class F>void read_scope(F&& action) const {table.read_scope(std::forward<F>(action));}
};
int main(int argc,char** argv) {
    ctdb::database<C,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t SELECT i,i/3 FROM generate_series(1,8) AS i;",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE ordered_{}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto row){
                auto const& value=ctdb::sql::get<0>(row);
                if constexpr(ctdb::detail::nullable_type(^^std::remove_cvref_t<decltype(value)>)) {
                    if(value)std::println("{}",*value);else std::println("");
                } else std::println("{}",value);
            }));
        };
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT 1+2 OFFSET 2*2">("arithmetic");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT (5::bigint) OFFSET (1::smallint)">("casts");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT COALESCE(NULL,2) OFFSET ABS(-2)">("functions");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT CASE WHEN 2>1 THEN 3 ELSE 1/0 END">("case");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT CASE 1 WHEN 1 THEN 2 ELSE 1/0 END">("simple_case");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT NULLIF(2,2) OFFSET NULLIF(1,1)">("null");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id OFFSET (1+1) ROWS FETCH FIRST (2*2) ROWS ONLY">("fetch");
        compare.template operator()<"SELECT n AS v FROM t ORDER BY n FETCH FIRST (1+1) ROWS WITH TIES">("ties");
        compare.template operator()<"SELECT n AS v FROM t ORDER BY n FETCH FIRST (NULL+1) ROWS WITH TIES">("null_ties");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT LENGTH('abc')">("length");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT (('3')::integer)">("text_cast");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT GREATEST(1,2,3) OFFSET LEAST(1,2)">("extrema");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT 9/2 OFFSET 5%3">("division");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT (1<<1)">("bitwise");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT (2-2)">("zero");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id OFFSET (4*4)">("past_end");
        compare.template operator()<"SELECT COUNT(*) AS v FROM t GROUP BY n ORDER BY COUNT(*),n LIMIT (1+1)">("groups");
        compare.template operator()<"SELECT DISTINCT n AS v FROM t ORDER BY n LIMIT (1+1)">("distinct");
        compare.template operator()<"SELECT a.id AS v FROM t a JOIN t b ON a.id=b.id ORDER BY a.id LIMIT (1+1)">("join");
        compare.template operator()<"SELECT 7 AS v LIMIT CASE WHEN TRUE THEN 1 ELSE 0 END">("standalone");
        compare.template operator()<"VALUES (1),(2),(3) ORDER BY 1 LIMIT (1+1)">("values");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT (NULL::bigint)">("typed_null");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT '3' OFFSET '2'">("unknown_text");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id FETCH FIRST abs(-2) ROWS ONLY">("fetch_function");
        compare.template operator()<"SELECT -(-2147483648) AS v LIMIT (1+1)">("signed_literal_width");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT (-(-2147483648))">("wide_literal_count");
        return 0;
    }
    allocation_probe::scope allocations;
    using Stream=Q<"SELECT id FROM t LIMIT CASE WHEN $1>0 THEN $1+1 ELSE 0 END">;
    static_assert(!Stream::plan.checked_expressions);
    static_assert(Q<"SELECT id+1 FROM t LIMIT ($1+1)">::plan.checked_expressions);
    CountedScan scan{db.get_table<"t">()};
    CHECK(Stream{}.execute(ctdb::sql::bind<C>(scan),{.p1=1},[](auto){}));
    CHECK(scan.scans==1 && scan.rows==2);
    using BoolStream=Q<"SELECT id FROM t LIMIT CASE WHEN $1 THEN 2 ELSE 0 END">;
    static_assert(!BoolStream::plan.checked_expressions);
    scan.scans=scan.rows=0;
    CHECK(BoolStream{}.execute(ctdb::sql::bind<C>(scan),{.p1=true},[](auto){}));
    CHECK(scan.scans==1 && scan.rows==2);
    scan.scans=scan.rows=0;
    CHECK(Stream{}.execute(ctdb::sql::bind<C>(scan),{.p1=0},[](auto){CHECK(false);}));
    CHECK(scan.scans==0 && scan.rows==0);
    std::int32_t seen{};
    CHECK(run<Dynamic>(db,[&](auto row){CHECK(row.v==++seen+2);},{.p1=2,.p2=1}));CHECK(seen==3);
    seen=0;CHECK(run<Dynamic>(db,[&](auto){++seen;},{.p1={},.p2={}}));CHECK(seen==8);
    auto error=[&]<ctdb::sql::fixed_string SQL>(ctdb::error expected) {
        auto result=run<Q<SQL>>(db,[](auto){CHECK(false);});
        CHECK(!result && result.error()==expected);
    };
    error.template operator()<"SELECT id FROM t LIMIT (1-2)">(ctdb::error::invalid_pagination);
    error.template operator()<"SELECT id FROM t OFFSET (1-2)">(ctdb::error::invalid_pagination);
    error.template operator()<"SELECT id FROM t WHERE FALSE LIMIT (1/0)">(ctdb::error::division_by_zero);
    error.template operator()<"SELECT id FROM t LIMIT (-(0-2147483647-1))">(ctdb::error::numeric_overflow);
    error.template operator()<"SELECT id FROM t LIMIT (2147483647+1)">(ctdb::error::numeric_overflow);
    error.template operator()<"SELECT id FROM t LIMIT (9223372036854775807::bigint+1)">(ctdb::error::numeric_overflow);
    error.template operator()<"SELECT id FROM t LIMIT 0 OFFSET (1/0)">(ctdb::error::division_by_zero);
    std::array<Dynamic::workspace_type,3> small;
    seen=0;CHECK(Dynamic{}.execute(db.view(),{.p1=1,.p2=0},[&](auto){++seen;},small));CHECK(seen==2);
    auto failed=Dynamic{}.execute(db.view(),{.p1=3,.p2=0},[](auto){CHECK(false);},small);
    CHECK(!failed && failed.error()==ctdb::error::workspace_exhausted);
    char directory[]="/dev/shm/ctdb-pagination-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        ctdb::transactional_database<C,16384,16> persistent;CHECK(persistent.create(path.data()));
        CHECK(persistent.begin());seed(persistent);CHECK(persistent.commit());
        using Read=S<"WITH picked AS(SELECT id FROM t ORDER BY id LIMIT ($1+1) OFFSET ($2*2)) SELECT id FROM picked ORDER BY id">;
        Read::workspace<8> work;seen=0;
        CHECK(Read{}.execute(persistent,{.p1=1,.p2=1},work,[&](auto row){CHECK(row.id==++seen+2);}));CHECK(seen==2);
        using Insert=S<"INSERT INTO t(id,n) SELECT id+10,n FROM t ORDER BY id LIMIT ($1+1) RETURNING id">;
        Insert::workspace<8> insert_work;seen=0;
        CHECK(Insert{}.execute(persistent,{.p1=1},insert_work,[&](auto){++seen;}));CHECK(seen==2);
        using Rollback=S<"WITH changed AS(UPDATE t SET n=99 WHERE id=1 RETURNING id) SELECT id FROM changed LIMIT ($1/0)">;
        Rollback::workspace<8> rollback_work;
        auto result=Rollback{}.execute(persistent,{.p1=1},rollback_work,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==ctdb::error::division_by_zero);
        CHECK(persistent.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==0);}));
        CHECK(persistent.compact());CHECK(persistent.close());CHECK(persistent.open(path.data()));
        CHECK(persistent.get_table<"t">().size()==10);CHECK(persistent.close());
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
