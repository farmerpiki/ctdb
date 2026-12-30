#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"text extrema line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,v TEXT,c CHAR(4))",64>;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,v TEXT)",128>;
using C=ctdb::sql::catalog<T,U>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,64> work;
    return Query{}.execute(db.view(),params,out,work);
}
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,1,"abc","a"}));CHECK(db.template insert<"t">({2,1,"Abc","a "}));
    CHECK(db.template insert<"t">({3,1,"bbc","b"}));CHECK(db.template insert<"t">({4,1,"ABD","A"}));
    CHECK(db.template insert<"t">({5,2,"",""}));CHECK(db.template insert<"t">({6,2,"é","é"}));
    CHECK(db.template insert<"t">({7,2,"😊","😊"}));CHECK(db.template insert<"t">({8,{}, {}, {}}));
}
using Min=Q<"SELECT MIN(v) AS v FROM t">;
static_assert(!Min::needs_workspace);
static_assert(!Q<"SELECT MAX(DISTINCT v) AS v FROM t">::needs_workspace);
static_assert(std::same_as<decltype(Min::result_type::v),std::optional<std::string_view>>);
static_assert(std::same_as<decltype(Q<"SELECT MIN(c) AS v FROM t">::result_type::v),std::optional<ctdb::character_view>>);
using Expr=Q<"SELECT COALESCE(MAX(btrim(v)),'fallback') AS v FROM t">;
static_assert(ctdb::detail::text_capacity(ctdb::detail::members<Expr::result_type>()[0])==64);
using Literal=Q<"SELECT MIN('a literal longer than the integer key') AS v FROM t">;
static_assert(ctdb::detail::text_capacity(ctdb::detail::members<Literal::result_type>()[0])==37);
int main(int argc,char** argv) {
    ctdb::database<C,16,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("\\pset null '<NULL>'\n{}; INSERT INTO t VALUES(1,1,'abc','a'),(2,1,'Abc','a '),(3,1,'bbc','b'),(4,1,'ABD','A'),(5,2,'',''),(6,2,'é','é'),(7,2,'😊','😊'),(8,NULL,NULL,NULL);",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto row) {
                if(!ctdb::detail::present(row.v))std::println("<NULL>");
                else {
                    auto const& value=ctdb::detail::unbox(row.v);
                    if constexpr(ctdb::detail::borrowed_text_type(^^decltype(row.v)))std::println("{}",ctdb::detail::raw_text(value));
                    else std::println("{}",value);
                }
            }));
            std::println("{}CASE type_{}",script?"\\echo ":"",name);
            if(script)std::println("SELECT pg_typeof((SELECT v FROM ({}) q LIMIT 1))::text;",SQL.view());
            else {
                using Value=ctdb::detail::scalar_t<decltype(Q<SQL>::result_type::v)>;
                if constexpr(std::same_as<Value,std::string_view>)std::println("text");
                else if constexpr(std::same_as<Value,ctdb::character_view>)std::println("character");
                else if constexpr(std::same_as<Value,std::int64_t>)std::println("bigint");
                else {static_assert(std::same_as<Value,std::int32_t>);std::println("integer");}
            }
        };
        compare.template operator()<"SELECT MIN(v) AS v FROM t">("min");
        compare.template operator()<"SELECT MAX(v) AS v FROM t">("max");
        compare.template operator()<"SELECT MIN(c) AS v FROM t">("min_char");
        compare.template operator()<"SELECT MAX(c) AS v FROM t">("max_char");
        compare.template operator()<"SELECT MIN(v) AS v FROM t WHERE FALSE">("empty");
        compare.template operator()<"SELECT MAX(NULL) AS v FROM t">("all_null");
        compare.template operator()<"SELECT MIN('x') AS v FROM t">("literal");
        compare.template operator()<"SELECT GREATEST(v,'CCC') AS v FROM t ORDER BY id">("ordered_greatest");
        compare.template operator()<"SELECT LEAST(v,'CCC') AS v FROM t ORDER BY id">("ordered_least");
        compare.template operator()<"SELECT GREATEST(c,'a') AS v FROM t ORDER BY id">("ordered_char_greatest");
        compare.template operator()<"SELECT LEAST(c,'a') AS v FROM t ORDER BY id">("ordered_char_least");
        compare.template operator()<"SELECT GREATEST(v,c) AS v FROM t ORDER BY id">("ordered_mixed_text");
        compare.template operator()<"SELECT GREATEST(c,v) AS v FROM t ORDER BY id">("ordered_mixed_char");
        compare.template operator()<"SELECT GREATEST(NULL,NULL) AS v FROM t WHERE id=1">("null_greatest");
        compare.template operator()<"SELECT LEAST(NULL,'',NULL,'z') AS v FROM t WHERE id=1">("null_least");
        compare.template operator()<"SELECT MIN(DISTINCT v) AS v FROM t">("min_distinct");
        compare.template operator()<"SELECT MAX(ALL v) AS v FROM t">("max_all");
        compare.template operator()<"SELECT MIN(v) FILTER(WHERE id<5) AS v FROM t">("filter");
        compare.template operator()<"SELECT MAX(v) FILTER(WHERE FALSE) AS v FROM t">("filter_empty");
        compare.template operator()<"SELECT MIN(v) AS v FROM t GROUP BY g ORDER BY g">("ordered_group_min");
        compare.template operator()<"SELECT MAX(v) AS v FROM t GROUP BY g ORDER BY g">("ordered_group_max");
        compare.template operator()<"SELECT GREATEST(MIN(v),MAX(v),'fallback') AS v FROM t GROUP BY g ORDER BY g">("ordered_nested_aggregates");
        compare.template operator()<"SELECT MIN(btrim(v)) AS v FROM t">("expression_argument");
        compare.template operator()<"SELECT length(MAX(v)) AS v FROM t">("nested_length");
        compare.template operator()<"SELECT COALESCE(MIN(v),'fallback') AS v FROM t WHERE FALSE">("empty_coalesce");
        compare.template operator()<"SELECT MIN(v) AS v FROM t GROUP BY g HAVING MAX(v) COLLATE \"C\">'a' ORDER BY g">("ordered_having");
        compare.template operator()<"SELECT GREATEST(v,'x') AS v FROM t GROUP BY GREATEST(v,'x') ORDER BY GREATEST(v,'x') COLLATE \"C\"">("ordered_group_expression");
        compare.template operator()<"SELECT DISTINCT ON(g) LEAST(v,'z') AS v FROM t ORDER BY g,LEAST(v,'z') COLLATE \"C\",id">("ordered_distinct_on");
        compare.template operator()<"SELECT MIN(a.v) AS v FROM t a LEFT JOIN t b ON a.id=b.id">("join");
        compare.template operator()<"SELECT v FROM t WHERE LEAST(v,'a')='a' ORDER BY id">("ordered_predicate");
        compare.template operator()<"SELECT MIN(v) FILTER(WHERE g=2) AS v FROM t GROUP BY g ORDER BY g">("ordered_group_filter");
        compare.template operator()<"SELECT right(v,1) AS v FROM t ORDER BY v COLLATE \"C\",id">("ordered_collated_input_shadow");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-text-extrema-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        CHECK(run<Q<"SELECT MAX(v) AS v FROM t">>(db,[&](auto row){
            CHECK(db.get_table<"t">().with_key(7,[&](auto source){CHECK(row.v->data()==source.v->data());}));
        }));
        CHECK(run<Q<"SELECT LEAST(v,$1) AS v FROM t WHERE id=1">>(db,[](auto row){CHECK(row.v=="aaa");},{.p1="aaa"}));
        CHECK(run<Q<"SELECT MIN($1) AS v FROM t">>(db,[](auto row){CHECK(row.v=="parameter");},{.p1="parameter"}));
        std::array<char,257> oversized;std::ranges::fill(oversized,'x');
        auto large=run<Q<"SELECT MAX($1) AS v FROM t">>(db,[](auto){CHECK(false);},{.p1=std::string_view(oversized.data(),oversized.size())});
        CHECK(!large && large.error()==ctdb::error::text_too_long);
        using Group=Q<"SELECT MIN(v) AS v FROM t GROUP BY g">;
        std::array<Group::workspace_type,1> short_work;
        auto short_result=Group{}.execute(db.view(),{},[](auto){CHECK(false);},short_work);
        CHECK(!short_result && short_result.error()==ctdb::error::workspace_exhausted);
        ctdb::transactional_database<C,16384,16,16> wal;CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
        using Chain=S<"WITH stats AS(SELECT MIN(btrim(v)) AS lo,MAX(v) AS hi FROM t), chosen AS(SELECT GREATEST(lo,hi) AS v FROM stats) INSERT INTO u(id,v) SELECT 1 AS id,v FROM chosen RETURNING v">;
        Chain::workspace<32> chain;CHECK(Chain{}.execute(wal,{},chain,[](auto row){CHECK(row.v=="😊");}));
        using LiteralChain=S<"WITH stats AS(SELECT MIN('a literal longer than the integer key') AS v FROM t) INSERT INTO u(id,v) SELECT 2 AS id,v FROM stats RETURNING v">;
        LiteralChain::workspace<32> literal;CHECK(LiteralChain{}.execute(wal,{},literal,[](auto row){CHECK(row.v=="a literal longer than the integer key");}));
        using Edit=S<"UPDATE t SET v=GREATEST(v,'m') WHERE id<5 RETURNING LEAST(v,'z') AS v">;
        Edit::workspace<32> edit;CHECK(Edit{}.execute(wal,{},edit,[](auto row){CHECK(row.v=="m");}));
        using Bad=S<"WITH changed AS(UPDATE t SET v='changed' RETURNING id,v) SELECT MIN(substring(v,1,4-id)) AS v FROM changed">;
        Bad::workspace<32> bad;auto failed=Bad{}.execute(wal,{},bad,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::substring_error);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.v=="m");}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"u">().with_key(1,[](auto row){CHECK(row.v=="😊");}));CHECK(wal.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
