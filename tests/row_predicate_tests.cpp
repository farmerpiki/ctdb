#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"row predicates line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Lookup=Q<"SELECT id FROM t WHERE (id,n)=(1,10)">;
static_assert(Lookup::uses_primary_key_lookup);
int main(int argc,char** argv) {
    char directory[]="/dev/shm/ctdb-row-predicates-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    ctdb::transactional_database<C,16384,16> db;
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    if(script)std::println("{}; INSERT INTO t VALUES(1,10,'a'),(2,10,'b'),(3,NULL,'c'),(4,NULL,NULL);",T::sql_text);
    else {CHECK(db.create(path.data()));CHECK(db.begin());CHECK(db.insert<"t">({1,10,"a"}));CHECK(db.insert<"t">({2,10,"b"}));CHECK(db.insert<"t">({3,{},"c"}));CHECK(db.insert<"t">({4,{},{}}));CHECK(db.commit());}
    {
        allocation_probe::scope allocations;
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            if(argc==2)std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {typename S<SQL>::template workspace<16> work;CHECK(S<SQL>{}.execute(db,{},work,[&](auto row){
                if(argc!=2)return;
                auto const emit=[](auto value) {
                    if constexpr(std::same_as<decltype(value),bool>)std::println("{}",value?"t":"f");
                    else std::println("{}",value);
                };
                if constexpr(ctdb::detail::nullable_type(^^decltype(row.v))) {if(row.v)emit(*row.v);else std::println("");}
                else emit(row.v);
            }));}
        };
        compare.template operator()<"SELECT ROW(1,2)<ROW(1,3) AS v">("less");
        compare.template operator()<"SELECT (1,2)<(1,1) AS v">("implicit");
        compare.template operator()<"SELECT ROW(1,2,3)<ROW(1,3,NULL) AS v">("early_decisive");
        compare.template operator()<"SELECT ROW(1,2,3)<ROW(1,NULL,4) AS v">("early_null");
        compare.template operator()<"SELECT ROW(1,2,3)=ROW(1,NULL,4) AS v">("equal_false_null");
        compare.template operator()<"SELECT ROW(1,2,3)<>ROW(1,NULL,4) AS v">("unequal_true_null");
        compare.template operator()<"SELECT ROW(1,2)<=ROW(1,2) AS v">("less_equal");
        compare.template operator()<"SELECT ROW(1,2)>=ROW(1,2) AS v">("greater_equal");
        compare.template operator()<"SELECT ROW(1,2)>ROW(1,2) AS v">("greater_equal_false");
        compare.template operator()<"SELECT ROW(1)=ROW(1::BIGINT) AS v">("widths");
        compare.template operator()<"SELECT (id,n)>(1,10) AS v FROM t ORDER BY id">("ordered_keyset");
        compare.template operator()<"SELECT id AS v FROM t WHERE (n,id)>(10,1) ORDER BY id">("ordered_where");
        compare.template operator()<"SELECT (id,n) IN ((1,10),(2,20),(3,NULL)) AS v FROM t ORDER BY id">("ordered_in");
        compare.template operator()<"SELECT (id,n) NOT IN ((1,10),(2,20),(3,NULL)) AS v FROM t ORDER BY id">("ordered_not_in");
        compare.template operator()<"SELECT ROW(n,tag) IS NULL AS v FROM t ORDER BY id">("ordered_is_null");
        compare.template operator()<"SELECT ROW(n,tag) IS NOT NULL AS v FROM t ORDER BY id">("ordered_is_not_null");
        compare.template operator()<"SELECT NOT(ROW(n,tag) IS NULL) AS v FROM t ORDER BY id">("ordered_not_is_null");
        compare.template operator()<"SELECT ROW() IS NULL AS v">("empty_is_null");
        compare.template operator()<"SELECT ROW() IS NOT NULL AS v">("empty_is_not_null");
        compare.template operator()<"SELECT (n,tag) IS DISTINCT FROM (NULL,NULL) AS v FROM t ORDER BY id">("ordered_distinct");
        compare.template operator()<"SELECT (n,tag) IS NOT DISTINCT FROM (NULL,NULL) AS v FROM t ORDER BY id">("ordered_not_distinct");
        compare.template operator()<"SELECT (NULL,1) IS DISTINCT FROM (NULL,1::BIGINT) AS v">("distinct_nulls");
        compare.template operator()<"SELECT COUNT(*) FILTER(WHERE (n,id)>=(10,1)) AS v FROM t">("filter");
        compare.template operator()<"SELECT id AS v FROM t GROUP BY id HAVING (SUM(n),COUNT(*))>(10,0) ORDER BY id">("ordered_having");
        compare.template operator()<"SELECT CASE WHEN (n,id)=(10,1) THEN 1 ELSE 0 END AS v FROM t ORDER BY id">("ordered_case");
        compare.template operator()<"SELECT (n,id)>(10,1) AS v FROM t GROUP BY n,id ORDER BY id">("ordered_group");
        compare.template operator()<"SELECT DISTINCT (n,id)>(10,1) AS v FROM t ORDER BY v NULLS FIRST">("ordered_distinct_result");
        compare.template operator()<"SELECT a.id AS v FROM t a JOIN t b ON (a.id,a.n)=(b.id,b.n) ORDER BY a.id">("ordered_join");
        compare.template operator()<"WITH c AS(SELECT id,(n,id)>(10,1) AS flag FROM t) SELECT id AS v FROM c WHERE flag ORDER BY id">("ordered_cte");
        compare.template operator()<"SELECT (length(tag),id)>(0,1) AS v FROM t ORDER BY id">("ordered_nested");
        compare.template operator()<"SELECT (tag COLLATE \"C\",id)>('b',1) AS v FROM t ORDER BY id">("ordered_text");
        compare.template operator()<"SELECT ((id,n)=(1,10)) IS TRUE AS v FROM t ORDER BY id">("ordered_boolean_test");
        compare.template operator()<"SELECT (n,1/(id-1))<(11,0) AS v FROM t WHERE id=1">("lazy_decisive");
        compare.template operator()<"SELECT (NULL::INTEGER,1/(id-1))<(11,0) AS v FROM t WHERE id=1">("lazy_null");
        compare.template operator()<"SELECT ROW() IS DISTINCT FROM ROW() AS v">("empty_distinct");
        compare.template operator()<"SELECT ROW() IS NOT DISTINCT FROM ROW() AS v">("empty_not_distinct");
        compare.template operator()<"SELECT (id,n) BETWEEN (1,9) AND (2,10) AS v FROM t ORDER BY id">("ordered_between");
        compare.template operator()<"SELECT (id,n) NOT BETWEEN SYMMETRIC (2,10) AND (1,9) AS v FROM t ORDER BY id">("ordered_between_symmetric_not");
        compare.template operator()<"SELECT (id,n) BETWEEN ASYMMETRIC (2,10) AND (1,9) AS v FROM t ORDER BY id">("ordered_between_asymmetric");
        compare.template operator()<"SELECT ((id,n))>((1,10)) AS v FROM t ORDER BY id">("ordered_parenthesized_rows");
        compare.template operator()<"SELECT (ROW(n,tag)) IS NULL AS v FROM t ORDER BY id">("ordered_parenthesized_null");
        compare.template operator()<"SELECT ROW(n,1/(id-1)) IS NULL AS v FROM t WHERE id=1">("lazy_row_null");
        compare.template operator()<"SELECT ROW(NULL,1/(id-1)) IS NOT NULL AS v FROM t WHERE id=1">("lazy_row_not_null");
        compare.template operator()<"SELECT NULL IS NULL AS v">("untyped_null_test");
        compare.template operator()<"SELECT NULL IS UNKNOWN AS v">("untyped_unknown_test");
        compare.template operator()<"UPDATE t SET n=CASE WHEN (id,n)=(1,10) THEN 11 ELSE n END RETURNING (id,n)=(1,11) AS v">("update");
        compare.template operator()<"DELETE FROM t WHERE (id,n) IN ((1,11),(2,10)) RETURNING (id,n) IS NOT DISTINCT FROM (1,11) AS v">("delete");
        compare.template operator()<"INSERT INTO t(id,n,tag) VALUES(5,20,'z') RETURNING (id,n)>(4,20) AS v">("insert");

        if(argc!=2) {
            using Inferred=Q<"SELECT id FROM t WHERE (id,n)>($1,$2)">;
            static_assert(std::same_as<decltype(Inferred::parameters::p1),std::optional<std::int32_t>>);
            static_assert(std::same_as<decltype(Inferred::parameters::p2),std::optional<std::int32_t>>);
            std::size_t matched{};
            CHECK(Inferred{}.execute(db.view(),{.p1=3,.p2=0},[&](auto row){CHECK(row.id==4 || row.id==5);++matched;}));
            CHECK(matched==2);
            using Params=Q<"SELECT ($1::INTEGER,$2::INTEGER)<($3::INTEGER,$4::INTEGER) AS v">;
            CHECK(Params{}.execute(db.view(),{.p1=1,.p2=2,.p3=1,.p4=3},[](auto row){CHECK(row.v==true);}));
            // A decisive or NULL first pair must not inspect the later division.
            using Lazy=Q<"SELECT ($1::INTEGER,1/$2::INTEGER)<(2,0) AS v">;
            CHECK(Lazy{}.execute(db.view(),{.p1=1,.p2=0},[](auto row){CHECK(row.v==true);}));
            CHECK(Lazy{}.execute(db.view(),{.p1={},.p2=0},[](auto row){CHECK(!row.v);}));
            auto const error=Lazy{}.execute(db.view(),{.p1=2,.p2=0},[](auto){CHECK(false);});
            CHECK(!error && error.error()==ctdb::error::division_by_zero);
            using Required=Q<"SELECT ROW(NULL,1/$1::INTEGER) IS NULL AS v">;
            auto const required=Required{}.execute(db.view(),{.p1=0},[](auto){CHECK(false);});
            CHECK(!required && required.error()==ctdb::error::division_by_zero);
            using Rollback=S<"WITH gone AS(DELETE FROM t RETURNING id) SELECT ROW(NULL,1/(id-3)) IS NULL AS v FROM gone">;
            Rollback::workspace<16> work;
            auto const rollback=Rollback{}.execute(db,{},work,[](auto){CHECK(false);});
            CHECK(!rollback && rollback.error().record==ctdb::error::division_by_zero);
            CHECK(db.get_table<"t">().size()==3);
            CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));CHECK(db.get_table<"t">().size()==3);
            CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
    }
    if(!script){CHECK(db.close());CHECK(::unlink(path.data())==0);}
    CHECK(::rmdir(directory)==0);
}
