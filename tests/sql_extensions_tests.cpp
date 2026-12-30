#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"SQL extensions line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",64>;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",64>;
using C=ctdb::sql::catalog<T,U>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,10,"one"}));CHECK(db.template insert<"t">({2,20,"two"}));
    CHECK(db.template insert<"t">({3,{},"éclair"}));CHECK(db.template insert<"t">({4,40,{}}));
}
using MixedCount=Q<"SELECT num_nulls(id,n,tag,NULL,TRUE) AS v FROM t">;
static_assert(std::same_as<decltype(MixedCount::result_type::v),std::int32_t>);
int main(int argc,char** argv) {
    char directory[]="/dev/shm/ctdb-sql-extensions-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; {}; INSERT INTO t VALUES(1,10,'one'),(2,20,'two'),(3,NULL,'éclair'),(4,40,NULL);",T::sql_text,U::sql_text);
        ctdb::transactional_database<C,16384,16,16> db;
        if(!script) {CHECK(db.create(path.data()));CHECK(db.begin());seed(db);CHECK(db.commit());}
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {typename S<SQL>::template workspace<32> work;CHECK(S<SQL>{}.execute(db,{},work,[](auto row){
                auto const emit=[](auto value) {
                    if constexpr(std::same_as<decltype(value),bool>)std::println("{}",value?"t":"f");
                    else std::println("{}",value);
                };
                if constexpr(ctdb::detail::nullable_type(^^decltype(row.v))) {if(row.v)emit(*row.v);else std::println("");}
                else emit(row.v);
            }));}
        };
        compare.template operator()<"SELECT DISTINCT 1 AS v">("standalone_distinct");
        compare.template operator()<"SELECT 1 AS v GROUP BY 1">("standalone_group");
        compare.template operator()<"SELECT CAST(NULL AS INTEGER) AS v GROUP BY 1">("standalone_null_group");
        compare.template operator()<"SELECT 1 AS v WHERE FALSE GROUP BY 1">("standalone_empty_group");
        compare.template operator()<"SELECT COUNT(DISTINCT 1) AS v">("standalone_distinct_count");
        compare.template operator()<"SELECT 2 BETWEEN SYMMETRIC NULL AND 1 AS v">("symmetric_null_lower");
        compare.template operator()<"SELECT 2 BETWEEN SYMMETRIC 3 AND NULL AS v">("symmetric_null_upper");
        compare.template operator()<"SELECT 'b' COLLATE \"C\" BETWEEN SYMMETRIC 'c' AND 'a' AS v">("symmetric_text");
        compare.template operator()<"SELECT 42 AS v">("standalone");
        compare.template operator()<"SELECT 42 AS v WHERE FALSE">("standalone_false");
        compare.template operator()<"SELECT COUNT(*) AS v">("standalone_count");
        compare.template operator()<"SELECT COUNT(*) AS v WHERE FALSE">("standalone_empty_count");
        compare.template operator()<"SELECT SUM(7) AS v">("standalone_sum");
        compare.template operator()<"SELECT SUM(7) AS v WHERE FALSE">("standalone_empty_sum");
        compare.template operator()<"SELECT 42 AS v OFFSET 1">("standalone_offset");
        compare.template operator()<"SELECT 42 AS v ORDER BY v FETCH FIRST 1 ROW WITH TIES">("standalone_fetch");
        compare.template operator()<"SELECT COUNT(*) AS v HAVING COUNT(*)=1">("standalone_having");
        compare.template operator()<"WITH c(k) AS(SELECT 42 AS v) SELECT k AS v FROM c">("standalone_cte");
        compare.template operator()<"SELECT TRUE::TEXT AS v">("bool_text_true");
        compare.template operator()<"SELECT FALSE::TEXT AS v">("bool_text_false");
        compare.template operator()<"SELECT CAST(NULL AS BOOLEAN)::TEXT AS v">("bool_text_null");
        compare.template operator()<"SELECT length((id>1)::TEXT) AS v FROM t ORDER BY id">("ordered_bool_text_nested");
        compare.template operator()<"SELECT bool_and(id>1)::TEXT AS v FROM t">("bool_text_aggregate");
        compare.template operator()<"SELECT 2 BETWEEN SYMMETRIC 3 AND 1 AS v">("symmetric_reversed");
        compare.template operator()<"SELECT 2 BETWEEN ASYMMETRIC 3 AND 1 AS v">("asymmetric_reversed");
        compare.template operator()<"SELECT 2 NOT BETWEEN SYMMETRIC 3 AND 1 AS v">("symmetric_not");
        compare.template operator()<"SELECT NULL BETWEEN SYMMETRIC 3 AND 1 AS v">("symmetric_null");
        compare.template operator()<"SELECT id BETWEEN SYMMETRIC n AND 1 AS v FROM t ORDER BY id">("ordered_symmetric_columns");
        compare.template operator()<"SELECT COUNT(*) FILTER(WHERE id BETWEEN SYMMETRIC 3 AND 1) AS v FROM t">("symmetric_filter");
        compare.template operator()<"WITH c(k,value,label) AS(SELECT id,n,tag FROM t) SELECT k AS v FROM c ORDER BY k">("ordered_aliases");
        compare.template operator()<"WITH c(k) AS(SELECT id,n,tag FROM t) SELECT k AS v FROM c WHERE n>10">("partial");
        compare.template operator()<"WITH c(k) AS(SELECT id AS n FROM t ORDER BY n DESC LIMIT 2) SELECT k AS v FROM c">("internal_order_alias");
        compare.template operator()<"WITH c(k,label) AS(SELECT id,tag FROM t), d(i,text_value) AS(SELECT k,label FROM c) SELECT length(text_value) AS v FROM d ORDER BY i">("ordered_chained_text");
        compare.template operator()<"WITH c(k,total) AS(SELECT id,SUM(n) AS s FROM t GROUP BY id) SELECT total AS v FROM c ORDER BY k">("ordered_grouped");
        compare.template operator()<"WITH c(k) AS(SELECT id FROM t) SELECT a.k AS v FROM c a JOIN c b ON a.k=b.k">("self_join");
        compare.template operator()<"WITH changed(k,value,label) AS(UPDATE t SET n=COALESCE(n,0)+1 RETURNING *) INSERT INTO u(id,n,tag) SELECT k,value,label FROM changed RETURNING id AS v">("mutation_aliases");
        compare.template operator()<"WITH selected(k,value) AS(SELECT id,n FROM u), changed(x) AS(UPDATE t SET n=selected.value+1 FROM selected WHERE t.id=selected.k RETURNING t.id) SELECT x AS v FROM changed">("update_from_aliases");
        compare.template operator()<"SELECT num_nulls(n,tag,id) AS v FROM t ORDER BY id">("ordered_nulls");
        compare.template operator()<"SELECT num_nonnulls(n,tag,TRUE,0,'',NULL) AS v FROM t ORDER BY id">("ordered_nonnulls");
        compare.template operator()<"SELECT num_nulls(NULL,num_nonnulls(n,tag),NULLIF(id,2)) AS v FROM t ORDER BY id">("ordered_nested_nulls");
        compare.template operator()<"SELECT id AS v FROM t WHERE num_nulls(n,tag)>0 ORDER BY id">("ordered_nulls_where");
        compare.template operator()<"SELECT num_nulls(SUM(n),MIN(tag),COUNT(*)) AS v FROM t GROUP BY id ORDER BY id">("ordered_nulls_group");
        compare.template operator()<"SELECT num_nonnulls(SUM(n),COUNT(*)) AS v FROM t WHERE FALSE">("ordered_nulls_empty");
        compare.template operator()<"SELECT COUNT(DISTINCT num_nulls(n,tag)) AS v FROM t">("ordered_nulls_distinct");
        compare.template operator()<"SELECT CASE WHEN id=1 THEN num_nulls(NULL,1) ELSE num_nonnulls(n,tag) END AS v FROM t ORDER BY id">("ordered_nulls_case");
        compare.template operator()<"SELECT COUNT(*) FILTER(WHERE num_nonnulls(n,tag)=2) AS v FROM t">("ordered_nulls_filter");
        compare.template operator()<"SELECT id AS v FROM t GROUP BY id HAVING num_nonnulls(SUM(n))>0 ORDER BY id">("ordered_nulls_having");
        compare.template operator()<"SELECT ascii(tag) AS v FROM t ORDER BY id">("ordered_ascii");
        compare.template operator()<"SELECT ascii('') AS v FROM t WHERE id=1">("ordered_ascii_empty");
        compare.template operator()<"SELECT ascii('😀') AS v FROM t WHERE id=1">("ordered_ascii_unicode");
        compare.template operator()<"SELECT ascii(CAST(tag AS TEXT)) AS v FROM t ORDER BY id">("ordered_ascii_char");
        compare.template operator()<"SELECT starts_with(tag,'t') AS v FROM t ORDER BY id">("ordered_prefix_function");
        compare.template operator()<"SELECT tag ^@ 't' AS v FROM t ORDER BY id">("ordered_prefix_operator");
        compare.template operator()<"SELECT tag ^@ 'é' AS v FROM t ORDER BY id">("ordered_prefix_unicode");
        compare.template operator()<"SELECT starts_with(tag,'') AS v FROM t ORDER BY id">("ordered_prefix_empty");
        compare.template operator()<"SELECT starts_with(tag,NULL) AS v FROM t ORDER BY id">("ordered_prefix_null");
        compare.template operator()<"SELECT starts_with(tag,'O') AS v FROM t ORDER BY id">("ordered_prefix_case");
        compare.template operator()<"SELECT NOT tag ^@ 'o' AS v FROM t ORDER BY id">("ordered_prefix_not");
        compare.template operator()<"SELECT (tag ^@ 'o') IS NOT FALSE AS v FROM t ORDER BY id">("ordered_prefix_is");
        compare.template operator()<"SELECT COUNT(*) FILTER(WHERE tag ^@ 'o') AS v FROM t">("ordered_prefix_filter");
        compare.template operator()<"SELECT num_nulls(MIN(tag)::TEXT) AS v FROM t GROUP BY tag ^@ 't' ORDER BY tag ^@ 't'">("ordered_prefix_group");
        compare.template operator()<"SELECT a.id AS v FROM t a JOIN t b ON starts_with(a.tag,b.tag) ORDER BY a.id">("ordered_prefix_join");
        compare.template operator()<"SELECT CAST(tag AS TEXT) AS v FROM t ORDER BY id">("ordered_text_cast");
        compare.template operator()<"SELECT TEXT 'literal' AS v FROM t WHERE id=1">("ordered_text_literal");
        compare.template operator()<"SELECT num_nulls(NULL::TEXT,NULL::INTEGER) AS v FROM t WHERE id=1">("ordered_text_null");
        compare.template operator()<"WITH c(k,label) AS(SELECT id,tag::TEXT AS v FROM t) SELECT label AS v FROM c ORDER BY k">("ordered_text_cte");
        compare.template operator()<"UPDATE t SET tag=tag::TEXT RETURNING num_nonnulls(ascii(tag),starts_with(tag,'t')) AS v">("text_mutation");
        compare.template operator()<"WITH c(i,label) AS(SELECT 99 AS k,TRUE::TEXT AS text_value) INSERT INTO u(id,tag) SELECT i,label FROM c RETURNING tag AS v">("standalone_insert_text");
        if(!script){CHECK(db.close());CHECK(::unlink(path.data())==0);}
        CHECK(::rmdir(directory)==0);return 0;
    }
    {
        allocation_probe::scope allocations;
        ctdb::transactional_database<C,16384,16,16> db;CHECK(db.create(path.data()));
        using Standalone=Q<"SELECT $1::INTEGER+1 AS v WHERE $2::BOOLEAN">;
        std::size_t standalone_rows{};
        CHECK(Standalone{}.execute(db.view(),{.p1=41,.p2=true},[&](auto row){CHECK(row.v==42);++standalone_rows;}));
        CHECK(standalone_rows==1);
        // No scan/lookup/read_scope methods: standalone execution must not touch storage.
        struct UnreadT {using row_type=T::row_type;};
        struct UnreadU {using row_type=U::row_type;};
        UnreadT unread_t;UnreadU unread_u;
        CHECK(Standalone{}.execute(ctdb::sql::bind<C>(unread_t,unread_u),{.p1=41,.p2=true},[](auto row){CHECK(row.v==42);}));

        CHECK(Standalone{}.execute(db.view(),{.p1=41,.p2=false},[](auto){CHECK(false);}));
        using ConstantError=Q<"SELECT 1/$1::INTEGER AS v">;
        auto const divide=ConstantError{}.execute(db.view(),{.p1=0},[](auto){CHECK(false);});
        CHECK(!divide && divide.error()==ctdb::error::division_by_zero);
        using InsertConstant=S<"WITH c(i,label) AS(SELECT 99 AS k,FALSE::TEXT AS label_value) INSERT INTO u(id,tag) SELECT i,label FROM c RETURNING tag">;
        InsertConstant::workspace<1> constant;
        CHECK(InsertConstant{}.execute(db,{},constant,[](auto row){CHECK(row.tag=="false");}));
        using RemoveConstant=S<"DELETE FROM u WHERE id=99">;
        RemoveConstant::workspace<1> remove;CHECK(RemoveConstant{}.execute(db,{},remove,[](auto){}));
        CHECK(db.begin());seed(db);CHECK(db.commit());
        using Copy=S<"WITH c(k,value,label) AS(SELECT id,n,tag FROM t), d(i,v,text_value) AS(SELECT k,value,label FROM c) INSERT INTO u(id,n,tag) SELECT i,v,text_value FROM d RETURNING id">;
        Copy::workspace<8> copy;std::size_t seen{};CHECK(Copy{}.execute(db,{},copy,[&](auto){++seen;}));CHECK(seen==4);
        CHECK(db.get_table<"u">().with_key(3,[](auto row){CHECK(row.tag=="éclair" && !row.n);}));
        using Bad=S<"WITH changed(k) AS(DELETE FROM u RETURNING id) SELECT 1/(k-3) AS v FROM changed">;
        Bad::workspace<8> bad;auto failed=Bad{}.execute(db,{},bad,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);CHECK(db.get_table<"u">().size()==4);
        using Params=Q<"SELECT num_nulls($1,n,$2) AS v FROM t WHERE id=$1 AND tag=$2">;
        static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<std::int32_t>>);
        static_assert(std::same_as<decltype(Params::parameters::p2),std::optional<std::string_view>>);
        CHECK(Params{}.execute(db.view(),{.p1=1,.p2="one"},[](auto row){CHECK(row.v==0);}));
        using Error=Q<"SELECT num_nulls(NULL,1/(id-3)) AS v FROM t ORDER BY id">;
        std::array<Error::workspace_type,8> scratch;
        auto error=Error{}.execute(db.view(),{},[](auto){CHECK(false);},scratch);
        CHECK(!error && error.error()==ctdb::error::division_by_zero);
        using CountUpdate=S<"UPDATE t SET n=num_nulls(n,tag),tag=COALESCE(tag,'x') RETURNING num_nonnulls(n,tag) AS v">;
        CountUpdate::workspace<8> count_update;CHECK(CountUpdate{}.execute(db,{},count_update,[](auto row){CHECK(row.v==2);}));
        using Prefix=Q<"SELECT id FROM t WHERE starts_with(tag,$1)">;
        std::size_t matched{};CHECK(Prefix{}.execute(db.view(),{.p1="é"},[&](auto row){CHECK(row.id==3);++matched;}));CHECK(matched==1);
        std::string_view const malformed{"\xff",1};
        auto invalid=Prefix{}.execute(db.view(),{.p1=malformed},[](auto){CHECK(false);});
        CHECK(!invalid && invalid.error()==ctdb::error::invalid_text_encoding);
        using CastText=S<"WITH c(k,label) AS(SELECT id,tag::TEXT AS text_value FROM t) UPDATE u SET tag=c.label FROM c WHERE u.id=c.k RETURNING u.tag">;
        CastText::workspace<8> cast_text;seen=0;CHECK(CastText{}.execute(db,{},cast_text,[&](auto){++seen;}));CHECK(seen==4);
        CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));CHECK(db.get_table<"u">().size()==4);CHECK(db.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);
    {
        allocation_probe::scope allocations;
        using Ch=ctdb::sql::create_table<"CREATE TABLE ch(id INTEGER PRIMARY KEY,c CHAR(8))",64>;
        using Out=ctdb::sql::create_table<"CREATE TABLE out(id INTEGER PRIMARY KEY,label TEXT)",64>;
        using Schema=ctdb::sql::catalog<Ch,Out>;
        ctdb::transactional_database<Schema,16384,8,8> db;CHECK(db.create(path.data()));CHECK(db.begin());
        CHECK(db.insert<"ch">({1,"éclair  "}));CHECK(db.insert<"ch">({2,"        "}));CHECK(db.commit());
        using Cast=ctdb::sql::statement<"WITH c(k,label) AS(SELECT id,c::TEXT AS v FROM ch), d(i,text_value) AS(SELECT k,label FROM c) INSERT INTO out(id,label) SELECT i,text_value FROM d RETURNING id,label",Schema>;
        Cast::workspace<8> work;CHECK(Cast{}.execute(db,{},work,[](auto row){CHECK(row.label==(row.id==1?"éclair":""));}));
        CHECK(db.close());CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
