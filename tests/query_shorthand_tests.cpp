#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"shorthand line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
int main(int argc,char** argv) {
    char directory[]="/dev/shm/ctdb-shorthand-XXXXXX";CHECK(::mkdtemp(directory));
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
        compare.template operator()<"TABLE t">("table");
        compare.template operator()<"TABLE t ORDER BY id DESC">("ordered_table");
        compare.template operator()<"TABLE t ORDER BY n-id DESC">("ordered_table_expression");
        compare.template operator()<"TABLE t ORDER BY n NULLS FIRST,id">("ordered_table_nulls");
        compare.template operator()<"TABLE t ORDER BY id LIMIT 1 OFFSET 1">("ordered_table_limit");
        compare.template operator()<"TABLE t ORDER BY id OFFSET 1 ROW FETCH NEXT ROW ONLY">("ordered_table_fetch");
        compare.template operator()<"TABLE t ORDER BY n FETCH FIRST ROW WITH TIES">("ordered_table_ties");
        compare.template operator()<"TABLE t LIMIT 0">("empty_table");
        compare.template operator()<"WITH c AS(TABLE t) TABLE c">("cte_table");
        compare.template operator()<"WITH c(k,v,label) AS(TABLE t) TABLE c ORDER BY k">("ordered_cte_rename");
        compare.template operator()<"WITH c AS(TABLE t), d AS(TABLE c) SELECT SUM(n) AS total FROM d">("cte_chain");
        compare.template operator()<"WITH c(k,v) AS(VALUES(1,NULL),(2,3)) TABLE c">("cte_values");
        compare.template operator()<"WITH c AS(TABLE t) SELECT t.id,c.n FROM t JOIN c ON t.id=c.id WHERE c.n NOTNULL">("cte_join");
        compare.template operator()<"SELECT NULL ISNULL AS a,NULL NOTNULL AS b,1 ISNULL AS c,1 NOTNULL AS d">("scalar_null");
        compare.template operator()<"SELECT FALSE NOTNULL AS a,TRUE ISNULL AS b,(NULL::BOOLEAN) NOTNULL AS c">("boolean_null");
        compare.template operator()<"SELECT NOT NULL ISNULL AS a,NOT NULL NOTNULL AS b,NOT (1 ISNULL OR NULL NOTNULL) AS c">("negation");
        compare.template operator()<"SELECT ROW(1,NULL) ISNULL AS a,ROW(1,NULL) NOTNULL AS b,NOT ROW(1,NULL) ISNULL AS c">("row_mixed");
        compare.template operator()<"SELECT ROW(1,2) NOTNULL AS a,ROW(NULL,NULL) ISNULL AS b">("row_full");
        compare.template operator()<"SELECT ROW() ISNULL AS a,ROW() NOTNULL AS b">("row_empty");
        compare.template operator()<"SELECT ((1,NULL)) NOTNULL AS a,((NULL,NULL)) ISNULL AS b">("row_nested_parens");
        compare.template operator()<"SELECT id FROM t WHERE n ISNULL OR tag NOTNULL">("where_null");
        compare.template operator()<"SELECT CASE WHEN n NOTNULL THEN n ELSE 0 END AS v FROM t">("case_null");
        compare.template operator()<"SELECT n ISNULL AS missing,COUNT(*) AS n FROM t GROUP BY n ISNULL HAVING COUNT(*) NOTNULL">("group_null");
        compare.template operator()<"SELECT SUM(n) FILTER(WHERE n NOTNULL) AS total FROM t">("filter_null");
        compare.template operator()<"VALUES(1 ISNULL),(NULL NOTNULL),(ROW(NULL,NULL) ISNULL)">("values_null");
        compare.template operator()<"WITH c AS(VALUES(3,30,'three')) INSERT INTO t TABLE c RETURNING id,n,tag">("insert_table");
        compare.template operator()<"UPDATE t SET n=NULL WHERE id=3 RETURNING id,n ISNULL AS missing,tag NOTNULL AS present">("update_return");
        compare.template operator()<"TABLE t ORDER BY n NULLS FIRST,id">("ordered_null_state");
        compare.template operator()<"WITH gone AS(DELETE FROM t WHERE n ISNULL RETURNING id,n,tag) TABLE gone">("delete_cte");
        compare.template operator()<"WITH changed AS(UPDATE t SET n=n+1 WHERE n NOTNULL RETURNING id,n,tag) TABLE changed">("update_cte");
        compare.template operator()<"INSERT INTO t TABLE t ON CONFLICT(id) DO NOTHING RETURNING id">("insert_conflict");
        compare.template operator()<"TABLE t ORDER BY id">("ordered_final");
        if(argc!=2) {
            using All=Q<"TABLE t">;
            using Select=Q<"SELECT * FROM t">;
            static_assert(std::same_as<decltype(All::result_type::id),decltype(Select::result_type::id)>);
            static_assert(std::same_as<decltype(All::result_type::n),decltype(Select::result_type::n)>);
            static_assert(std::same_as<decltype(All::result_type::tag),decltype(Select::result_type::tag)>);
            using Limited=Q<"TABLE t ORDER BY id LIMIT $1 OFFSET $2">;
            std::array<Limited::workspace_type,16> scratch;
            std::size_t seen{};
            CHECK(Limited{}.execute(db.view(),{.p1=1,.p2=1},[&](auto row){CHECK(row.id==2);++seen;},scratch));CHECK(seen==1);
            CHECK(Q<"SELECT $1::INTEGER ISNULL AS missing">{}.execute(db.view(),{.p1=std::nullopt},[](auto row){CHECK(row.missing==true);}));
            CHECK(Q<"SELECT ROW(1,1/$1::INTEGER) ISNULL AS missing">{}.execute(db.view(),{.p1=0},[](auto row){CHECK(row.missing==false);}));
            CHECK(Q<"SELECT ROW(NULL,1/$1::INTEGER) NOTNULL AS present">{}.execute(db.view(),{.p1=0},[](auto row){CHECK(row.present==false);}));
            auto const error=Q<"SELECT (1/$1::INTEGER) NOTNULL AS present">{}.execute(db.view(),{.p1=0},[](auto){CHECK(false);});
            CHECK(!error && error.error()==ctdb::error::division_by_zero);
            using Rollback=S<"WITH gone AS(DELETE FROM t RETURNING id), bad AS(SELECT (1/0) NOTNULL AS v) TABLE bad">;
            Rollback::workspace<16> rollback;
            auto const failed=Rollback{}.execute(db,{},rollback,[](auto){CHECK(false);});
            CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);CHECK(db.get_table<"t">().size()==2);
            // CTE storage owns text before the source row is deleted.
            using Lifetime=S<"WITH c AS(TABLE t ORDER BY id LIMIT 1), gone AS(DELETE FROM t WHERE id=1 RETURNING id) TABLE c">;
            Lifetime::workspace<16> lifetime;
            CHECK(Lifetime{}.execute(db,{},lifetime,[](auto row){CHECK(row.id==1 && row.tag=="one");}));
            CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));CHECK(db.get_table<"t">().size()==1);
            CHECK(Q<"TABLE t">{}.execute(db.view(),[](auto row){CHECK(row.id==2 && row.n==21 && row.tag=="two");}));
            CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
    }
    if(!script){CHECK(db.close());CHECK(::unlink(path.data())==0);}
    CHECK(::rmdir(directory)==0);
}
