#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"distinct on line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,n INTEGER,tag TEXT,c CHAR(4))",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,64> work;
    return Query{}.execute(db.view(),params,out,work);
}
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,1,4,"a","a"}));CHECK(db.template insert<"t">({2,1,9,"a","a "}));
    CHECK(db.template insert<"t">({3,1,9,"b","b"}));CHECK(db.template insert<"t">({4,2,2,"b","b"}));
    CHECK(db.template insert<"t">({5,2,{},"", ""}));CHECK(db.template insert<"t">({6,{},1,{}, {}}));
    CHECK(db.template insert<"t">({7,{},3,"a ","a"}));CHECK(db.template insert<"t">({8,3,3,"a ","a"}));
}
using Latest=Q<"SELECT DISTINCT ON(g) id AS v FROM t ORDER BY g,n DESC NULLS LAST,id">;
static_assert(Latest::needs_workspace && Latest::scratch_capacity(64)==64);
static_assert(Q<"SELECT DISTINCT ON(g) id AS v FROM t ORDER BY g,id LIMIT 1">::scratch_capacity(64)==64);
static_assert(ctdb::detail::members<Latest::result_type>().size()==1);
int main(int argc,char** argv) {
    ctdb::database<C,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES(1,1,4,'a','a'),(2,1,9,'a','a '),(3,1,9,'b','b'),(4,2,2,'b','b'),(5,2,NULL,'',''),(6,NULL,1,NULL,NULL),(7,NULL,3,'a ','a'),(8,3,3,'a ','a');",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto row) {
                bool first=true;
                template for(constexpr auto field:std::define_static_array(ctdb::detail::members<decltype(row)>())) {
                    if(!std::exchange(first,false))std::print("|");
                    auto const& value=row.[:field:];
                    if constexpr(ctdb::detail::nullable_type(std::meta::type_of(field))) {if(value)std::print("{}",*value);}
                    else std::print("{}",value);
                }
                std::println();
            }));
        };
        compare.template operator()<"SELECT DISTINCT ON(g) id AS v FROM t ORDER BY g,n DESC NULLS LAST,id">("ordered_latest");
        compare.template operator()<"SELECT DISTINCT ON(g) id AS v FROM t ORDER BY g DESC NULLS LAST,n DESC,id">("ordered_nulls");
        compare.template operator()<"SELECT DISTINCT ON(g) id AS v FROM t ORDER BY g,id LIMIT 2 OFFSET 1">("ordered_page");
        compare.template operator()<"SELECT DISTINCT ON(g) g AS v FROM t">("unordered_keys");
        compare.template operator()<"SELECT DISTINCT ON(g,n) g AS v FROM t ORDER BY n,g,id">("ordered_reordered");
        compare.template operator()<"SELECT DISTINCT ON(g,n) g AS v FROM t ORDER BY g">("partial_keys");
        compare.template operator()<"SELECT DISTINCT ON(g,g) id AS v FROM t ORDER BY g,id">("ordered_duplicate_keys");
        compare.template operator()<"SELECT DISTINCT ON(1) g AS v FROM t ORDER BY 1">("ordered_ordinal");
        compare.template operator()<"SELECT DISTINCT ON(v) n AS v FROM t ORDER BY v">("ordered_alias");
        compare.template operator()<"SELECT DISTINCT ON(n) n AS v FROM t ORDER BY n">("ordered_alias_preference");
        compare.template operator()<"SELECT DISTINCT ON(g%2) id AS v FROM t ORDER BY g%2,id DESC">("ordered_expression");
        compare.template operator()<"SELECT DISTINCT ON(COALESCE(g,0)) id AS v FROM t ORDER BY COALESCE(g,0),id">("ordered_coalesce");
        compare.template operator()<"SELECT DISTINCT ON(tag COLLATE \"C\") id AS v FROM t ORDER BY tag COLLATE \"C\",id">("ordered_text");
        compare.template operator()<"SELECT DISTINCT ON(c COLLATE \"C\") id AS v FROM t ORDER BY c COLLATE \"C\",id">("ordered_char");
        compare.template operator()<"SELECT DISTINCT ON(g) SUM(n) AS v FROM t GROUP BY g ORDER BY g">("ordered_grouped");
        compare.template operator()<"SELECT DISTINCT ON(COUNT(*)) COUNT(*) AS v FROM t GROUP BY g ORDER BY COUNT(*)">("ordered_aggregate_key");
        compare.template operator()<"SELECT DISTINCT ON(COUNT(DISTINCT n)) COUNT(DISTINCT n) AS v FROM t GROUP BY g ORDER BY COUNT(DISTINCT n)">("ordered_distinct_aggregate");
        compare.template operator()<"SELECT DISTINCT ON(g) SUM(n) AS v FROM t GROUP BY g HAVING COUNT(*)>1 ORDER BY g">("ordered_having");
        compare.template operator()<"SELECT DISTINCT ON(a.g) a.id AS v FROM t a JOIN t b ON a.id=b.id ORDER BY a.g,a.id">("ordered_join");
        compare.template operator()<"SELECT DISTINCT ON(g) a.id AS v FROM t a FULL JOIN t b USING(g) ORDER BY g,a.id,b.id">("ordered_full_using");
        compare.template operator()<"SELECT DISTINCT ON(g) id AS v FROM t WHERE FALSE ORDER BY g,id">("empty");
        compare.template operator()<"SELECT DISTINCT ON(g) id AS v FROM t ORDER BY g,id LIMIT 0">("zero_limit");
        compare.template operator()<"SELECT DISTINCT ON((1+0)) id AS v FROM t ORDER BY (1+0),id">("constant_key");
        compare.template operator()<"SELECT DISTINCT ON(v) n AS v FROM t ORDER BY 1 DESC NULLS LAST">("ordered_alias_ordinal");
        compare.template operator()<"SELECT DISTINCT ON(g) n AS g,n AS v FROM t ORDER BY g">("ordered_alias_shadow");
        compare.template operator()<"SELECT DISTINCT ON(n%2) SUM(n) AS v FROM t GROUP BY n ORDER BY n%2,SUM(n),n">("ordered_group_winner");
        compare.template operator()<"SELECT DISTINCT ON(COUNT(*)) COUNT(*) AS v FROM t">("single_aggregate");
        compare.template operator()<"SELECT DISTINCT ON(COUNT(*)) 42 AS v FROM t">("hidden_aggregate");
        compare.template operator()<"SELECT DISTINCT ON(2) g AS a,g AS v FROM t ORDER BY 2">("ordered_duplicate_projection");
        compare.template operator()<"SELECT DISTINCT ON(COUNT(*)) COUNT(*) AS v FROM t GROUP BY g ORDER BY v">("ordered_aggregate_alias");
        compare.template operator()<"SELECT DISTINCT ON(v) COUNT(*) AS v FROM t GROUP BY g ORDER BY COUNT(*)">("ordered_alias_aggregate");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-distinct-on-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
    allocation_probe::scope allocations;
    std::array<std::int32_t,4> expected{2,4,8,7};std::size_t count{};
    CHECK(run<Latest>(db,[&](auto row){CHECK(row.v==expected[count++]);}));CHECK(count==4);
    using Page=Q<"SELECT DISTINCT ON(g) id AS v FROM t ORDER BY g,id LIMIT 2">;
    std::array<Page::workspace_type,2> short_work;
    auto result=Page{}.execute(db.view(),{},[](auto){CHECK(false);},short_work);
    CHECK(!result && result.error()==ctdb::error::workspace_exhausted);
    CHECK(run<Q<"SELECT DISTINCT ON(g+$1) id AS v FROM t ORDER BY g+$1,id">>(db,[](auto){},{.p1=2}));
    auto bad=run<Q<"SELECT DISTINCT ON(1/(id-4)) id AS v FROM t ORDER BY 1/(id-4),id">>(db,[](auto){CHECK(false);});
    CHECK(!bad && bad.error()==ctdb::error::division_by_zero);
    ctdb::transactional_database<C,16384,16> wal;CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
    using Good=ctdb::sql::statement<"WITH changed AS (UPDATE t SET n=COALESCE(n,0)+1 RETURNING id,g,n) SELECT DISTINCT ON(g) id FROM changed ORDER BY g,n DESC,id",C>;
    Good::workspace<32> good;std::size_t emitted{};
    CHECK(Good{}.execute(wal,{},good,[&](auto){++emitted;}));CHECK(emitted==4);
    using Bad=ctdb::sql::statement<"WITH changed AS (UPDATE t SET n=n+10 RETURNING id,g) SELECT DISTINCT ON(1/(id-4)) id FROM changed ORDER BY 1/(id-4),id",C>;
    Bad::workspace<32> bad_work;auto failed=Bad{}.execute(wal,{},bad_work,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
    CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==5);}));
    CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
    CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==5);}));CHECK(wal.close());
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
