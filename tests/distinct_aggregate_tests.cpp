#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"distinct aggregate line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,n INTEGER,flag BOOLEAN,tag TEXT,c CHAR(4))",32>;
using O=ctdb::sql::create_table<"CREATE TABLE o(id INTEGER PRIMARY KEY,n BIGINT)">;
using C=ctdb::sql::catalog<T,O>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,64> work;
    return Query{}.execute(db.view(),params,out,work);
}
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,1,1,true,"a","a"}));CHECK(db.template insert<"t">({2,1,1,false,"a","a "}));
    CHECK(db.template insert<"t">({3,1,2,true,"b","b"}));CHECK(db.template insert<"t">({4,2,2,false,"b","b"}));
    CHECK(db.template insert<"t">({5,2,3,true,"", ""}));CHECK(db.template insert<"t">({6,2,{}, {}, {}, {}}));
    CHECK(db.template insert<"t">({7,{},3,true,"a ","a"}));CHECK(db.template insert<"t">({8,{},3,false,"a ","a"}));
}
using Distinct=Q<"SELECT COUNT(DISTINCT n) AS v FROM t">;
static_assert(Distinct::needs_workspace && Distinct::scratch_capacity(64)==64);
static_assert(!Q<"SELECT MIN(DISTINCT n) AS v FROM t">::needs_workspace);
static_assert(!Q<"SELECT BOOL_AND(DISTINCT flag) AS v FROM t">::needs_workspace);
static_assert(std::same_as<decltype(Distinct::result_type::v),std::int64_t>);
using Shared=Q<"SELECT COUNT(DISTINCT n),SUM(DISTINCT n) FROM t">;
static_assert(ctdb::detail::members<Shared::distinct_arguments>().size()==1);
using DifferentFilters=Q<"SELECT COUNT(DISTINCT n) FILTER(WHERE flag),SUM(DISTINCT n) FILTER(WHERE NOT flag) FROM t">;
static_assert(ctdb::detail::members<DifferentFilters::distinct_arguments>().size()==2);
int main(int argc,char** argv) {
    ctdb::database<C,16,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES(1,1,1,true,'a','a'),(2,1,1,false,'a','a '),(3,1,2,true,'b','b'),(4,2,2,false,'b','b'),(5,2,3,true,'',''),(6,2,NULL,NULL,NULL,NULL),(7,NULL,3,true,'a ','a'),(8,NULL,3,false,'a ','a');",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto row) {
                if constexpr(ctdb::detail::nullable_type(^^decltype(row.v))) {if(row.v)std::println("{}",*row.v);else std::println("");}
                else std::println("{}",row.v);
            }));
        };
        compare.template operator()<"SELECT COUNT(DISTINCT n) AS v FROM t">("count");
        compare.template operator()<"SELECT SUM(DISTINCT n) AS v FROM t">("sum");
        compare.template operator()<"SELECT COUNT(DISTINCT tag) AS v FROM t">("text");
        compare.template operator()<"SELECT COUNT(DISTINCT c) AS v FROM t">("character");
        compare.template operator()<"SELECT COUNT(DISTINCT flag) AS v FROM t">("boolean");
        compare.template operator()<"SELECT COUNT(DISTINCT NULL) AS v FROM t">("null");
        compare.template operator()<"SELECT COUNT(DISTINCT 1) AS v FROM t">("constant");
        compare.template operator()<"SELECT COUNT(DISTINCT n)+SUM(DISTINCT n)+COUNT(n)+SUM(n) AS v FROM t">("composed");
        compare.template operator()<"SELECT COUNT(DISTINCT n+g) AS v FROM t">("expression");
        compare.template operator()<"SELECT COUNT(DISTINCT n) AS v FROM t GROUP BY g ORDER BY g">("ordered_group");
        compare.template operator()<"SELECT COUNT(DISTINCT n)+SUM(DISTINCT n) AS v FROM t GROUP BY g HAVING COUNT(DISTINCT n)>1 ORDER BY g">("ordered_having");
        compare.template operator()<"SELECT COUNT(DISTINCT n) FILTER(WHERE flag) AS v FROM t GROUP BY g ORDER BY g">("ordered_filter");
        compare.template operator()<"SELECT COUNT(DISTINCT n)+COUNT(DISTINCT tag) AS v FROM t GROUP BY g ORDER BY g">("ordered_different_arguments");
        compare.template operator()<"SELECT SUM(DISTINCT n) FILTER(WHERE FALSE) AS v FROM t">("filter_empty");
        compare.template operator()<"SELECT SUM(DISTINCT 1/(n-n)) FILTER(WHERE FALSE) AS v FROM t">("filter_lazy");
        compare.template operator()<"SELECT MIN(DISTINCT n)+MAX(DISTINCT n) AS v FROM t">("idempotent");
        compare.template operator()<"SELECT BIT_XOR(DISTINCT n) AS v FROM t">("xor");
        compare.template operator()<"SELECT COUNT(DISTINCT n) AS v FROM t WHERE FALSE">("empty_count");
        compare.template operator()<"SELECT SUM(DISTINCT n) AS v FROM t WHERE FALSE">("empty_sum");
        compare.template operator()<"SELECT COUNT(DISTINCT a.n) AS v FROM t a JOIN t b USING(g)">("join");
        compare.template operator()<"SELECT DISTINCT COUNT(DISTINCT n) AS v FROM t GROUP BY g ORDER BY v">("ordered_select_distinct");
        compare.template operator()<"SELECT COUNT(ALL n) AS v FROM t">("all");
        compare.template operator()<"SELECT COUNT(DISTINCT n) FILTER(WHERE flag)+SUM(DISTINCT n) FILTER(WHERE NOT flag) AS v FROM t">("different_filters");
        compare.template operator()<"SELECT COUNT(DISTINCT n)+SUM(DISTINCT n)+BIT_XOR(DISTINCT n) AS v FROM t">("shared_key");
        compare.template operator()<"SELECT g AS v FROM t GROUP BY g HAVING COUNT(DISTINCT n)>1 ORDER BY g">("ordered_hidden_having");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-distinct-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        CHECK(run<Distinct>(db,[](auto row){CHECK(row.v==3);}));
        CHECK(run<Q<"SELECT COUNT(DISTINCT n)+SUM(DISTINCT n) AS v FROM t WHERE n>$1">>(db,[](auto row){CHECK(row.v==7);},{.p1=1}));
        CHECK(run<Q<"SELECT SUM(DISTINCT n::bigint) AS v FROM t">>(db,[](auto row){CHECK(row.v==6);}));
        CHECK(run<Q<"SELECT COUNT(DISTINCT tag) AS v FROM t">>(db,[](auto row){CHECK(row.v==4);}));
        CHECK(run<Q<"SELECT COUNT(DISTINCT c) AS v FROM t">>(db,[](auto row){CHECK(row.v==3);}));
        CHECK(run<Q<"SELECT COUNT(DISTINCT n) AS v FROM t HAVING COUNT(DISTINCT n)<COUNT(n)">>(db,[](auto row){CHECK(row.v==3);}));
        std::array<Distinct::workspace_type,1> short_work;
        auto short_result=Distinct{}.execute(db.view(),[](auto){CHECK(false);},short_work);
        CHECK(!short_result && short_result.error()==ctdb::error::workspace_exhausted);
        using Empty=Q<"SELECT COUNT(DISTINCT n) AS v FROM t WHERE FALSE">;
        CHECK(Empty{}.execute(db.view(),[](auto row){CHECK(row.v==0);}));
        auto invalid=run<Q<"SELECT COUNT(DISTINCT 1/(n-1)) AS v FROM t">>(db,[](auto){CHECK(false);});
        CHECK(!invalid && invalid.error()==ctdb::error::division_by_zero);
        CHECK(run<Q<"SELECT SUM(DISTINCT 2147483647+n) AS v FROM t WHERE FALSE">>(db,[](auto row){CHECK(!row.v);}));
        ctdb::transactional_database<C,16384,16,16> wal;CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
        using Insert=S<"INSERT INTO o(id,n) SELECT 1 AS id,COUNT(DISTINCT n) AS n FROM t RETURNING n">;
        Insert::workspace<64> insert;CHECK(Insert{}.execute(wal,{},insert,[](auto row){CHECK(row.n==3);}));
        using Changed=S<"WITH changed AS (UPDATE t SET n=n WHERE g=1 RETURNING n) SELECT SUM(DISTINCT n) AS v FROM changed">;
        Changed::workspace<64> changed;CHECK(Changed{}.execute(wal,{},changed,[](auto row){CHECK(row.v==3);}));
        using Rollback=S<"WITH changed AS (UPDATE t SET n=n+1 RETURNING n) SELECT SUM(DISTINCT 1/(n-2)) AS v FROM changed">;
        Rollback::workspace<64> rollback;auto failed=Rollback{}.execute(wal,{},rollback,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==1);}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"o">().with_key(1,[](auto row){CHECK(row.n==3);}));CHECK(wal.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
