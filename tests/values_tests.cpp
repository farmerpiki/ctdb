#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"VALUES line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Types=Q<"VALUES(1::SMALLINT,TRUE,'a'),(2::BIGINT,NULL,'longest')">;
static_assert(std::same_as<decltype(Types::result_type::column1),std::int64_t>);
static_assert(std::same_as<decltype(Types::result_type::column2),std::optional<bool>>);
static_assert(Types::output_capacity(100)==2);
static_assert(ctdb::detail::text_capacity(^^Types::result_type::column3)==7);
int main(int argc,char** argv) {
    char directory[]="/dev/shm/ctdb-values-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    ctdb::transactional_database<C,16384,16> db;
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    if(script)std::println("{}; INSERT INTO t VALUES(1,10,'one'),(2,20,'two');",T::sql_text);
    else {CHECK(db.create(path.data()));CHECK(db.begin());CHECK(db.insert<"t">({1,10,"one"}));CHECK(db.insert<"t">({2,20,"two"}));CHECK(db.commit());}
    {
        allocation_probe::scope allocations;
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            if(argc==2)std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {typename S<SQL>::template workspace<16> work;CHECK(S<SQL>{}.execute(db,{},work,[&](auto row){
                if(argc!=2)return;
                bool first=true;
                template for(constexpr auto member:std::define_static_array(ctdb::detail::members<decltype(row)>())) {
                    if(!first)std::print("|");first=false;
                    auto const emit=[](auto value) {
                        if constexpr(std::same_as<decltype(value),bool>)std::print("{}",value?"t":"f");
                        else std::print("{}",value);
                    };
                    auto const& value=row.[:member:];
                    if constexpr(ctdb::detail::nullable_type(std::meta::type_of(member))) {if(value)emit(*value);}
                    else emit(value);
                }
                std::println("");
            }));}
        };
        compare.template operator()<"VALUES(1)">("one");
        compare.template operator()<"VALUES(1,2),(3,4+4),(7,77)">("arithmetic");
        compare.template operator()<"VALUES(NULL,'a'),(1,NULL),(NULL,'longest')">("nullable");
        compare.template operator()<"VALUES(NULL),(NULL)">("all_null");
        compare.template operator()<"VALUES(1::SMALLINT),(2::BIGINT)">("widths");
        compare.template operator()<"VALUES('12'),(3)">("unknown_integer");
        compare.template operator()<"VALUES('t'),(FALSE)">("unknown_boolean");
        compare.template operator()<"VALUES(TRUE::TEXT),(FALSE::TEXT),(NULL)">("text_cast");
        compare.template operator()<"VALUES(3),(1),(2) ORDER BY column1">("ordered_alias");
        compare.template operator()<"VALUES(3,1),(1,2),(2,3) ORDER BY 2 DESC">("ordered_ordinal");
        compare.template operator()<"VALUES(3),(NULL),(1),(NULL) ORDER BY column1 NULLS FIRST">("ordered_nulls");
        compare.template operator()<"VALUES(3),(1),(2) LIMIT 1 OFFSET 1">("offset");
        compare.template operator()<"VALUES(2),(1),(1),(3) ORDER BY 1 FETCH FIRST 1 ROW WITH TIES">("ties");
        compare.template operator()<"VALUES(1),(2) LIMIT 0">("zero");
        compare.template operator()<"WITH c AS(VALUES(1,2),(3,4)) SELECT * FROM c">("cte_default_names");
        compare.template operator()<"WITH c(k,v) AS(VALUES(1,2),(3,4)) SELECT k,v FROM c ORDER BY k">("ordered_cte_names");
        compare.template operator()<"WITH c(k) AS(VALUES(1,2),(3,4)) SELECT k,column2 FROM c">("cte_partial");
        compare.template operator()<"WITH c(k,v) AS(VALUES(1,2),(3,4)), d AS(SELECT k,v+1 AS v FROM c) SELECT SUM(v) AS total FROM d">("chained_aggregate");
        compare.template operator()<"WITH c(k,v) AS(VALUES(1,2),(1,4),(2,NULL)) SELECT k,SUM(v) AS total,COUNT(*) AS n FROM c GROUP BY k ORDER BY k">("ordered_group");
        compare.template operator()<"WITH c(k) AS(VALUES(1),(1),(NULL)) SELECT DISTINCT k FROM c ORDER BY k">("ordered_distinct");
        compare.template operator()<"WITH c(k) AS(VALUES(1),(3)) SELECT t.id,c.k FROM t FULL JOIN c ON t.id=c.k ORDER BY t.id NULLS LAST">("ordered_join");
        compare.template operator()<"WITH c(label) AS(VALUES('one'),('two'),(NULL)) SELECT length(label) AS n FROM c">("strings");
        compare.template operator()<"WITH c(a,b) AS(VALUES(1,2),(NULL,3)) SELECT (a,b)>(1,1) AS flag FROM c">("row_predicates");
        compare.template operator()<"WITH c(k,v,label) AS(VALUES(3,30,'three'),(4,NULL,'four')) INSERT INTO t(id,n,tag) SELECT k,v,label FROM c RETURNING id,n,tag">("insert");
        compare.template operator()<"WITH c(k,v) AS(VALUES(1,11),(2,22)) UPDATE t SET n=c.v FROM c WHERE t.id=c.k RETURNING t.id,t.n">("update_from");
        compare.template operator()<"WITH c(k) AS(VALUES(3),(4)) DELETE FROM t USING c WHERE t.id=c.k RETURNING t.id">("delete_using");
        compare.template operator()<"WITH changed AS(UPDATE t SET tag='updated' WHERE id=1 RETURNING id) VALUES(1),(2)">("mutation_then_values");
        compare.template operator()<"SELECT id,n,tag FROM t ORDER BY id">("ordered_final_state");

        compare.template operator()<"WITH v(x) AS(VALUES(1),(2),(3)) SELECT any_value(x) AS v FROM v">("any_integer");
        compare.template operator()<"WITH v(x) AS(VALUES(NULL)) SELECT any_value(x) AS v FROM v">("any_all_null");
        compare.template operator()<"WITH v(x) AS(VALUES(NULL),(1),(2)) SELECT any_value(x) AS v FROM v">("any_skip_null");
        compare.template operator()<"WITH v(x) AS(VALUES(NULL),('one'),('two')) SELECT length(any_value(x)) AS v FROM v">("any_text");
        compare.template operator()<"WITH v(x) AS(VALUES(NULL),(TRUE),(FALSE)) SELECT any_value(x) AS v FROM v">("any_boolean");
        compare.template operator()<"WITH v(x) AS(VALUES(1),(2)) SELECT any_value(x) AS v FROM v WHERE FALSE">("any_empty");
        compare.template operator()<"WITH v(k,x) AS(VALUES(1,NULL),(1,10),(2,20)) SELECT k,any_value(x) AS v FROM v GROUP BY k ORDER BY k">("ordered_any_group");
        compare.template operator()<"WITH v(x) AS(VALUES(NULL),(1),(1)) SELECT any_value(DISTINCT x) AS v FROM v">("any_distinct");
        compare.template operator()<"WITH v(x) AS(VALUES(1),(2)) SELECT any_value(x) FILTER(WHERE x>1) AS v FROM v">("any_filter");
        compare.template operator()<"WITH v(k,x) AS(VALUES(1,NULL),(1,10),(2,20)) SELECT k FROM v GROUP BY k HAVING any_value(x)>10">("any_having");
        compare.template operator()<"VALUES('z'),('a'),(NULL) ORDER BY column1 COLLATE \"C\" NULLS LAST">("ordered_text");
        compare.template operator()<"VALUES((1,2)=(1,2)),((1,NULL)=(1,2))">("row_cells");
        compare.template operator()<"VALUES(CASE WHEN TRUE THEN 1 ELSE 2 END),(COALESCE(NULL,3))">("conditional_cells");
        compare.template operator()<"VALUES(1,3),(2,2),(3,1) ORDER BY column1-column2">("ordered_expression");
        compare.template operator()<"VALUES(1,3),(2,2),(3,1) ORDER BY CASE WHEN column1=column2 THEN 0 ELSE column1 END">("ordered_case_expression");
        if(argc!=2) {
            struct Unread {using row_type=T::row_type;};Unread unread;
            std::int32_t unscanned{};
            CHECK(Q<"VALUES(1),(2)">{}.execute(ctdb::sql::bind<C>(unread),[&](auto row){CHECK(row.column1==++unscanned);}));CHECK(unscanned==2);
            using Overflow=Q<"VALUES(2147483647+1),(1::BIGINT)">;
            auto const overflow=Overflow{}.execute(db.view(),[](auto){CHECK(false);});
            CHECK(!overflow && overflow.error()==ctdb::error::numeric_overflow);
            using BadText=Q<"VALUES('bad'),(1)">;
            auto const bad_text=BadText{}.execute(db.view(),[](auto){CHECK(false);});
            CHECK(!bad_text && bad_text.error()==ctdb::error::invalid_text_representation);
            using AggregateError=Q<"SELECT any_value(1/(id-2)) AS v FROM t">;
            auto const aggregate_error=AggregateError{}.execute(db.view(),[](auto){CHECK(false);});
            CHECK(!aggregate_error && aggregate_error.error()==ctdb::error::division_by_zero);
            using Params=Q<"VALUES($1,1),($2,2::BIGINT) ORDER BY 2">;
            static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<std::string_view>>);
            std::array<Params::workspace_type,2> scratch;std::size_t seen{};
            CHECK(Params{}.execute(db.view(),{.p1="a",.p2="b"},[&](auto row){CHECK(row.column1==(seen++?"b":"a"));},scratch));CHECK(seen==2);
            using Inferred=Q<"VALUES($1),(2)">;
            static_assert(std::same_as<decltype(Inferred::parameters::p1),std::optional<std::int32_t>>);
            CHECK(Inferred{}.execute(db.view(),{.p1=1},[](auto row){CHECK(row.column1==1 || row.column1==2);}));
            using Error=Q<"VALUES(1),(1/$1::INTEGER)">;
            auto const error=Error{}.execute(db.view(),{.p1=0},[](auto){CHECK(false);});
            CHECK(!error && error.error()==ctdb::error::division_by_zero);
            using Rollback=S<"WITH gone AS(DELETE FROM t RETURNING id), c(v) AS(VALUES(1),(1/0)) SELECT v FROM c">;
            Rollback::workspace<8> work;
            auto const rollback=Rollback{}.execute(db,{},work,[](auto){CHECK(false);});
            CHECK(!rollback && rollback.error().record==ctdb::error::division_by_zero);CHECK(db.get_table<"t">().size()==2);
            using Numeric=S<"WITH c(v) AS(SELECT SUM(9223372036854775807::BIGINT) AS s) SELECT any_value(v) AS v FROM c">;
            Numeric::workspace<2> numeric;
            CHECK(Numeric{}.execute(db,{},numeric,[](auto row){CHECK(row.v && *row.v==ctdb::numeric_integer{std::int64_t{9223372036854775807}});}));
            using TextLifetime=S<"WITH c(v) AS(SELECT any_value(tag) AS sample FROM t WHERE id=1), gone AS(DELETE FROM t WHERE id=1 RETURNING id) INSERT INTO t(id,tag) SELECT 9 AS id,v FROM c RETURNING tag">;
            TextLifetime::workspace<4> text_lifetime;
            CHECK(TextLifetime{}.execute(db,{},text_lifetime,[](auto row){CHECK(row.tag=="updated");}));
            CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));CHECK(db.get_table<"t">().size()==2);
            CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
    }
    if(!script){CHECK(db.close());CHECK(::unlink(path.data())==0);}
    CHECK(::rmdir(directory)==0);
}
