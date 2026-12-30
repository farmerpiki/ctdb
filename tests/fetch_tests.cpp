#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"fetch line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,n INTEGER,tag TEXT,c CHAR(4))",32>;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T,U>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,64> work;
    return Query{}.execute(db.view(),params,out,work);
}
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,1,10,"a","a"}));CHECK(db.template insert<"t">({2,1,10,"a","a "}));
    CHECK(db.template insert<"t">({3,2,10,"b","b"}));CHECK(db.template insert<"t">({4,2,20,"b","b"}));
    CHECK(db.template insert<"t">({5,3,20,"", ""}));CHECK(db.template insert<"t">({6,3,{}, {}, {}}));
    CHECK(db.template insert<"t">({7,4,{},"a ","a"}));CHECK(db.template insert<"t">({8,4,30,"a ","a"}));
}
using Ties=Q<"SELECT id AS v FROM t ORDER BY n FETCH FIRST 1 ROW WITH TIES">;
using Only=Q<"SELECT id AS v FROM t ORDER BY n FETCH NEXT 1 ROW ONLY">;
static_assert(Ties::needs_workspace && Ties::scratch_capacity(64)==64 && Ties::output_capacity(64)==64);
static_assert(Only::scratch_capacity(64)==1 && Only::output_capacity(64)==1);
using Streaming=Q<"SELECT id AS v FROM t FETCH NEXT 2 ROWS ONLY">;
static_assert(!Streaming::needs_workspace);
static_assert(Q<"SELECT id FROM t ORDER BY n FETCH FIRST 0 ROWS WITH TIES">::output_capacity(64)==0);
using Params=Q<"SELECT id AS v FROM t ORDER BY n OFFSET $1 ROWS FETCH NEXT $2 ROWS WITH TIES">;
static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<std::int64_t>>);
static_assert(std::same_as<decltype(Params::parameters::p2),std::optional<std::int64_t>>);
int main(int argc,char** argv) {
    ctdb::database<C,16,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES(1,1,10,'a','a'),(2,1,10,'a','a '),(3,2,10,'b','b'),(4,2,20,'b','b'),(5,3,20,'',''),(6,3,NULL,NULL,NULL),(7,4,NULL,'a ','a'),(8,4,30,'a ','a');",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto row) {
                if constexpr(ctdb::detail::nullable_type(^^decltype(row.v))) {if(row.v)std::println("{}",*row.v);else std::println("");}
                else std::println("{}",row.v);
            }));
        };
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id FETCH FIRST ROW ONLY">("ordered_default");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id FETCH NEXT 3 ROWS ONLY">("ordered_next");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id OFFSET 2 ROWS FETCH FIRST 3 ROWS ONLY">("ordered_offset");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id FETCH FIRST 3 ROWS ONLY OFFSET 2 ROW">("ordered_offset_after");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id FETCH FIRST (+2) ROWS ONLY">("ordered_parenthesized");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n FETCH FIRST 1 ROW WITH TIES">("ties");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n FETCH FIRST ROWS WITH TIES">("ties_default");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n FETCH NEXT 4 ROWS WITH TIES">("ties_second_group");
        compare.template operator()<"SELECT n AS v FROM t ORDER BY n OFFSET 1 ROW FETCH FIRST 1 ROW WITH TIES">("ties_offset_inside");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n DESC FETCH FIRST 1 ROW WITH TIES">("ties_nulls");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n DESC NULLS LAST FETCH FIRST 1 ROW WITH TIES">("ties_desc");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n,g FETCH FIRST 1 ROW WITH TIES">("ties_multiple_keys");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id FETCH FIRST 0 ROWS WITH TIES">("zero");
        compare.template operator()<"SELECT id AS v FROM t WHERE FALSE ORDER BY n FETCH FIRST 2 ROWS WITH TIES">("empty");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n FETCH FIRST 99 ROWS WITH TIES">("past_end");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n OFFSET 99 ROWS FETCH NEXT ROW WITH TIES">("offset_past_end");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n%10 FETCH FIRST ROW WITH TIES">("ties_expression");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY tag COLLATE \"C\" DESC NULLS LAST FETCH FIRST 1 ROW WITH TIES">("ties_text");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY c COLLATE \"C\" OFFSET 1 ROW FETCH FIRST ROW WITH TIES">("ties_char");
        compare.template operator()<"SELECT COUNT(*) AS v FROM t GROUP BY g ORDER BY COUNT(*) FETCH FIRST 1 ROW WITH TIES">("ties_grouped");
        compare.template operator()<"SELECT SUM(n) AS v FROM t GROUP BY g HAVING COUNT(*)>1 ORDER BY SUM(n) FETCH NEXT ROW WITH TIES">("ties_having");
        compare.template operator()<"SELECT COUNT(DISTINCT n) AS v FROM t GROUP BY g ORDER BY COUNT(DISTINCT n) FETCH FIRST ROW WITH TIES">("ties_distinct_aggregate");
        compare.template operator()<"SELECT DISTINCT n AS v FROM t ORDER BY n FETCH NEXT 2 ROWS WITH TIES">("ordered_distinct");
        compare.template operator()<"SELECT DISTINCT ON(g,n) g AS v FROM t ORDER BY g FETCH FIRST 2 ROWS WITH TIES">("ties_distinct_on");
        compare.template operator()<"SELECT a.id AS v FROM t a JOIN t b ON a.id=b.id ORDER BY a.n FETCH FIRST ROW WITH TIES">("ties_join");
        compare.template operator()<"SELECT COUNT(*) AS v FROM t ORDER BY COUNT(*) FETCH FIRST ROW WITH TIES">("single_aggregate");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY 1 USING > FETCH FIRST 3 ROWS ONLY">("ordered_using_ordinal");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n USING > NULLS LAST,id USING < FETCH FIRST 4 ROWS ONLY">("ordered_using_multi");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY n USING > FETCH FIRST ROW WITH TIES">("using_nulls");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id FETCH FIRST NULL ROWS ONLY">("ordered_null_fetch");
        compare.template operator()<"SELECT id AS v FROM t ORDER BY id LIMIT NULL OFFSET NULL">("ordered_null_limit_offset");
        std::println("{}CASE nullable_count",script?"\\echo ":"");
        if(script)std::println("PREPARE ctdb_fetch_null(bigint,bigint) AS SELECT id AS v FROM t ORDER BY n OFFSET $1 ROWS FETCH NEXT $2 ROWS WITH TIES; EXECUTE ctdb_fetch_null(NULL,NULL);");
        else CHECK(run<Params>(db,[](auto row){std::println("{}",row.v);}));
        return 0;
    }
    char directory[]="/dev/shm/ctdb-fetch-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        std::size_t streamed{};CHECK(Streaming{}.execute(db.view(),{},[&](auto){++streamed;}));CHECK(streamed==2);
        std::size_t seen{};CHECK(run<Ties>(db,[&](auto row){CHECK(row.v<=3);++seen;}));CHECK(seen==3);
        std::array<Ties::workspace_type,1> short_work;
        auto short_result=Ties{}.execute(db.view(),{},[](auto){CHECK(false);},short_work);
        CHECK(!short_result && short_result.error()==ctdb::error::workspace_exhausted);
        std::array<Only::workspace_type,1> only;seen=0;
        CHECK(Only{}.execute(db.view(),{},[&](auto row){CHECK(row.v<=3);++seen;},only));CHECK(seen==1);
        seen=0;CHECK(run<Params>(db,[&](auto){++seen;},{.p1=1,.p2=1}));CHECK(seen==2);
        seen=0;CHECK(run<Params>(db,[&](auto){++seen;},{.p1={},.p2={}}));CHECK(seen==8);
        auto invalid=run<Params>(db,[](auto){CHECK(false);},{.p1=0,.p2=-1});CHECK(!invalid && invalid.error()==ctdb::error::invalid_pagination);
        CHECK(run<Q<"SELECT 1/(id-id) AS v FROM t ORDER BY id FETCH FIRST 0 ROWS WITH TIES">>(db,[](auto){CHECK(false);}));
        auto failure=run<Q<"SELECT id AS v FROM t ORDER BY 1/(id-8) FETCH FIRST ROW WITH TIES">>(db,[](auto){CHECK(false);});
        CHECK(!failure && failure.error()==ctdb::error::division_by_zero);
        ctdb::transactional_database<C,16384,16,16> wal;CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
        using Copy=S<"WITH chosen AS(SELECT id,n FROM t ORDER BY n FETCH FIRST ROW WITH TIES) INSERT INTO u(id,n) SELECT id,n FROM chosen RETURNING id">;
        Copy::workspace<32> copy;seen=0;CHECK(Copy{}.execute(wal,{},copy,[&](auto){++seen;}));CHECK(seen==3);
        using Edit=S<"WITH changed AS(UPDATE t SET n=COALESCE(n,0)+1 RETURNING id,n) SELECT id FROM changed ORDER BY n DESC FETCH FIRST ROW WITH TIES">;
        Edit::workspace<32> edit;CHECK(Edit{}.execute(wal,{},edit,[](auto row){CHECK(row.id==8);}));
        using Bad=S<"WITH changed AS(UPDATE t SET n=n+10 RETURNING id) SELECT id FROM changed ORDER BY 1/(id-8) FETCH FIRST ROW WITH TIES">;
        Bad::workspace<32> bad;auto failed=Bad{}.execute(wal,{},bad,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==11);}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"u">().with_key(3,[](auto row){CHECK(row.n==10);}));CHECK(wal.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
