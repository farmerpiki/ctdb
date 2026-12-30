#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"character line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,c CHAR(4),v TEXT)",16>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
using OtherWidth=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,c CHAR(3),v TEXT)",16>;
using Defaults=ctdb::sql::create_table<"CREATE TABLE d(id INTEGER PRIMARY KEY,c CHARACTER(1) DEFAULT 'a     ')",1>;
static_assert(ctdb::detail::disk::schema_id<C>()!=ctdb::detail::disk::schema_id<ctdb::sql::catalog<OtherWidth>>());
static_assert(ctdb::character_view("a ")==ctdb::character_view("a"));
static_assert(ctdb::character_view("a ")!="b");
template<class Query,class DB,class F>auto run(DB& db,F out) {std::array<typename Query::workspace_type,16> work;return Query{}.execute(db.view(),out,work);}
int main(int argc,char** argv) {
    ctdb::database<C,16> db;
    CHECK(db.insert<"t">({1,"a","a "}));CHECK(db.insert<"t">({2,"a   ","a"}));CHECK(db.insert<"t">({3,"é",{}}));CHECK(db.insert<"t">({4,{},"z"}));
    CHECK(!db.insert<"t">({5,"abcde",{}}));CHECK(db.insert<"t">({5,"abcd   ",{}}));
    CHECK(db.get_table<"t">().with_key(1,[](auto r){CHECK(r.c->raw()=="a   ");}));
    CHECK(db.get_table<"t">().with_key(3,[](auto r){CHECK(r.c->raw()=="é   ");}));
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES(1,'a','a '),(2,'a   ','a'),(3,'é',NULL),(4,NULL,'z'),(5,'abcd   ',NULL);",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto row) {
                auto emit=[](auto const& value) {
                    using V=std::remove_cvref_t<decltype(value)>;
                    if constexpr(std::same_as<V,ctdb::character_view>)std::println("{}",value.raw());
                    else std::println("{}",value);
                };
                if constexpr(ctdb::detail::nullable_type(^^decltype(row.v))) {if(row.v)emit(*row.v);else std::println("");}
                else emit(row.v);
            }));
            std::println("{}CASE type_{}",script?"\\echo ":"",name);
            if(script)std::println("SELECT pg_typeof((SELECT v FROM ({}) q LIMIT 1))::text;",SQL.view());
            else {
                using Value=ctdb::detail::scalar_t<decltype(Q<SQL>::result_type::v)>;
                if constexpr(std::same_as<Value,ctdb::character_view>)std::println("character");
                else if constexpr(std::same_as<Value,std::string_view>)std::println("text");
                else {static_assert(std::same_as<Value,std::int32_t>);std::println("integer");}
            }
        };
        compare.template operator()<"SELECT c AS v FROM t ORDER BY id">("ordered_padding");
        compare.template operator()<"SELECT id AS v FROM t WHERE c='a '">("unknown_literal");
        compare.template operator()<"SELECT id AS v FROM t WHERE c=v">("text_comparison");
        compare.template operator()<"SELECT id AS v FROM t WHERE c LIKE 'a___'">("like_padding");
        compare.template operator()<"SELECT id AS v FROM t WHERE c LIKE c">("char_pattern");
        compare.template operator()<"SELECT COALESCE(c,'x ') AS v FROM t ORDER BY id">("ordered_char_coalesce");
        compare.template operator()<"SELECT COALESCE(c,v) AS v FROM t ORDER BY id">("ordered_text_coalesce");
        compare.template operator()<"SELECT COALESCE(v,c) AS v FROM t ORDER BY id">("ordered_reverse_coalesce");
        compare.template operator()<"SELECT NULLIF(c,'a ') AS v FROM t ORDER BY id">("ordered_nullif");
        compare.template operator()<"SELECT NULLIF(c,v) AS v FROM t ORDER BY id">("ordered_mixed_nullif");
        compare.template operator()<"SELECT NULLIF(v,c) AS v FROM t ORDER BY id">("ordered_reverse_nullif");
        compare.template operator()<"SELECT CASE c WHEN 'a ' THEN 'match' ELSE 'other' END AS v FROM t ORDER BY id">("ordered_simple_case");
        compare.template operator()<"SELECT c AS v FROM t GROUP BY c ORDER BY c COLLATE \"C\"">("ordered_grouping");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-character-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope probe;
        auto invalid=db.insert<"t">({6,ctdb::character_view(std::string_view("\xc0\xaf",2)),{}});
        CHECK(!invalid && invalid.error()==ctdb::error::invalid_text_encoding);
        std::size_t count{};
        CHECK(run<Q<"SELECT id FROM t WHERE c='a '">>(db,[&](auto){++count;}));CHECK(count==2);
        count=0;CHECK(run<Q<"SELECT id FROM t WHERE c=v">>(db,[&](auto row){CHECK(row.id==2);++count;}));CHECK(count==1);
        CHECK(run<Q<"SELECT c,COUNT(*) AS n FROM t GROUP BY c HAVING COUNT(*)>1 ORDER BY c COLLATE \"C\"">>(db,[](auto row){CHECK(row.n==2 && row.c->raw()=="a   ");}));
        count=0;CHECK(run<Q<"SELECT id FROM t WHERE c LIKE 'a___'">>(db,[&](auto){++count;}));CHECK(count==3);
        CHECK(run<Q<"SELECT COALESCE(c,'x ') AS v FROM t WHERE id=4">>(db,[](auto row){CHECK(row.v.raw()=="x ");}));
        CHECK(run<Q<"SELECT COALESCE(c,v) AS v FROM t WHERE id=1">>(db,[](auto row){CHECK(row.v->raw()=="a   ");}));
        ctdb::transactional_database<C,8192,16> wal;
        CHECK(wal.create(path.data()));CHECK(wal.begin());CHECK(wal.insert<"t">({1,"a","a "}));CHECK(wal.commit());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"t">().with_key(1,[](auto r){CHECK(r.c->raw()=="a   ");}));
        using Update=S<"UPDATE t SET c='é' RETURNING c">;Update::workspace<16> update;
        CHECK(Update{}.execute(wal,{},update,[](auto r){CHECK(r.c->raw()=="é   ");}));
        using Bad=S<"UPDATE t SET c='longer' RETURNING c">;Bad::workspace<16> bad;
        auto result=Bad{}.execute(wal,{},bad,[](auto){CHECK(false);});CHECK(!result && result.error().record==ctdb::error::text_too_long);
        using Cte=S<"WITH changed AS (UPDATE t SET c='b' RETURNING c) SELECT c FROM changed">;Cte::workspace<16> cte;
        CHECK(Cte{}.execute(wal,{},cte,[](auto r){CHECK(r.c->raw()=="b   ");}));
        using ToText=S<"UPDATE t SET v=c RETURNING v">;ToText::workspace<16> to_text;
        CHECK(ToText{}.execute(wal,{},to_text,[](auto r){CHECK(r.v=="b");}));
        using FromText=S<"UPDATE t SET c=v RETURNING c">;FromText::workspace<16> from_text;
        CHECK(FromText{}.execute(wal,{},from_text,[](auto r){CHECK(r.c->raw()=="b   ");}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"t">().with_key(1,[](auto r){CHECK(r.c->raw()=="b   ");}));CHECK(wal.close());
        CHECK(::unlink(path.data())==0);
        using DefaultSchema=ctdb::sql::catalog<Defaults>;
        ctdb::transactional_database<DefaultSchema,8192,16> defaults;
        CHECK(defaults.create(path.data()));
        using InsertDefault=ctdb::sql::statement<"INSERT INTO d(id) VALUES(1) RETURNING c",DefaultSchema>;
        InsertDefault::workspace<16> default_work;
        CHECK(InsertDefault{}.execute(defaults,{},default_work,[](auto r){CHECK(r.c->raw()=="a");}));
        CHECK(defaults.begin());CHECK(defaults.insert<"d">({2,"a     "}));CHECK(defaults.commit());
        CHECK(defaults.close());CHECK(defaults.open(path.data()));
        CHECK(defaults.get_table<"d">().with_key(2,[](auto r){CHECK(r.c->raw()=="a");}));
        CHECK(defaults.close());CHECK(::unlink(path.data())==0);
        ctdb::persistent_database<C,16> snapshot;
        CHECK(snapshot.insert<"t">({1,"é",{}}));CHECK(snapshot.checkpoint(path.data()));
        CHECK(snapshot.erase<"t">(1));CHECK(snapshot.restore(path.data()));
        CHECK(snapshot.get_table<"t">().with_key(1,[](auto r){CHECK(r.c->raw()=="é   ");}));
    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
