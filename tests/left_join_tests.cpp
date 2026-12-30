#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"left join line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using L=ctdb::sql::create_table<"CREATE TABLE l(id INTEGER PRIMARY KEY,r INTEGER,n INTEGER NOT NULL)">;
using R=ctdb::sql::create_table<"CREATE TABLE r(id INTEGER PRIMARY KEY,n INTEGER NOT NULL,label TEXT NOT NULL)",32>;
using O=ctdb::sql::create_table<"CREATE TABLE o(id INTEGER PRIMARY KEY,label TEXT)",32>;
using C=ctdb::sql::catalog<L,R,O>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,32> work;
    return Query{}.execute(db.view(),params,out,work);
}
using Indexed=Q<"SELECT a.id,b.id AS bid,b.label FROM l a LEFT JOIN r b ON a.r=b.id ORDER BY a.id">;
using Scanned=Q<"SELECT a.id,b.id AS bid FROM l a LEFT JOIN r b ON a.n=b.n">;
static_assert(Indexed::uses_primary_key_join && !Scanned::uses_primary_key_join);
static_assert(std::same_as<decltype(Indexed::result_type::id),std::int32_t>);
static_assert(std::same_as<decltype(Indexed::result_type::bid),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Indexed::result_type::label),std::optional<std::string_view>>);
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"l">({1,1,10}));CHECK(db.template insert<"l">({2,2,20}));CHECK(db.template insert<"l">({3,99,30}));
    CHECK(db.template insert<"l">({4,{},40}));CHECK(db.template insert<"l">({5,1,50}));
    CHECK(db.template insert<"r">({1,10,"a"}));CHECK(db.template insert<"r">({2,0,""}));CHECK(db.template insert<"r">({3,10,"unused"}));CHECK(db.template insert<"r">({9,50,"nine"}));
}
using Full=Q<"SELECT a.id AS aid,b.id AS bid,b.label FROM l a FULL JOIN r b ON a.r=b.id">;
using Right=Q<"SELECT a.id AS aid,b.id AS bid FROM l a RIGHT OUTER JOIN r b ON a.r=b.id">;
using Reverse=Q<"SELECT a.id FROM l a RIGHT JOIN r b ON a.id=b.id">;
static_assert(std::same_as<decltype(Full::result_type::aid),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Full::result_type::bid),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Right::result_type::bid),std::int32_t>);
static_assert(Reverse::uses_primary_key_join && Reverse::uses_reverse_primary_key_join);
static_assert(!Q<"SELECT a.id FROM l a FULL JOIN r b ON a.r=b.id WHERE a.id=1">::uses_primary_key_lookup);
using Narrow=ctdb::sql::create_table<"CREATE TABLE narrow(a INTEGER PRIMARY KEY,k SMALLINT,t CHAR(4))",32>;
using Wide=ctdb::sql::create_table<"CREATE TABLE wide(b INTEGER PRIMARY KEY,k BIGINT,t TEXT)",32>;
using MixedCatalog=ctdb::sql::catalog<Narrow,Wide>;
template<ctdb::sql::fixed_string SQL>using Mixed=ctdb::sql::query<SQL,MixedCatalog>;
using Widened=Mixed<"SELECT k FROM narrow LEFT JOIN wide USING(k)">;
static_assert(std::same_as<decltype(Widened::result_type::k),std::optional<std::int64_t>>);
using Star=Mixed<"SELECT * FROM narrow FULL JOIN wide USING(t,k)">;
static_assert([] consteval {
    auto fields=ctdb::detail::members<Star::result_type>();
    return fields.size()==4 && std::meta::identifier_of(fields[0])=="t" && std::meta::identifier_of(fields[1])=="k" && std::meta::identifier_of(fields[2])=="a" && std::meta::identifier_of(fields[3])=="b";
}());
void mixed_cases(bool script) {
    ctdb::database<MixedCatalog,8,8> db;
    CHECK(db.insert<"narrow">({1,1,"x"}));CHECK(db.insert<"narrow">({2,2,"y"}));CHECK(db.insert<"narrow">({3,{},""}));
    CHECK(db.insert<"wide">({1,1,"x"}));CHECK(db.insert<"wide">({2,40000,"z"}));CHECK(db.insert<"wide">({3,{},""}));
    if(script)std::println("{}; {}; INSERT INTO narrow VALUES(1,1,'x'),(2,2,'y'),(3,NULL,''); INSERT INTO wide VALUES(1,1,'x'),(2,40000,'z'),(3,NULL,'');",Narrow::sql_text,Wide::sql_text);
    auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
        std::println("{}CASE {}",script?"\\echo ":"",name);
        if(script)std::println("{};",SQL.view());
        else CHECK(run<Mixed<SQL>>(db,[](auto row){
            if(!row.v)std::println("");
            else if constexpr(requires {row.v->to_chars(nullptr,nullptr);}) {
                std::array<char,128> buffer;
                auto result=row.v->to_chars(buffer.data(),buffer.data()+buffer.size());CHECK(result.ec==std::errc{});
                std::println("{}",std::string_view(buffer.data(),result.ptr));
            } else std::println("{}",*row.v);
        }));
    };
    compare.template operator()<"SELECT k AS v FROM narrow LEFT JOIN wide USING(k) ORDER BY k">("ordered_using_widen_left");
    compare.template operator()<"SELECT k AS v FROM narrow FULL JOIN wide USING(k) ORDER BY k">("ordered_using_widen_full");
    compare.template operator()<"SELECT SUM(k) AS v FROM narrow FULL JOIN wide USING(k)">("using_widen_sum");
    compare.template operator()<"SELECT length(t) AS v FROM narrow RIGHT JOIN wide USING(t) ORDER BY t COLLATE \"C\"">("ordered_using_character_right");
    compare.template operator()<"SELECT length(t) AS v FROM narrow FULL JOIN wide USING(t) ORDER BY t COLLATE \"C\"">("ordered_using_character_full");
    compare.template operator()<"SELECT length(t) AS v FROM wide FULL JOIN narrow USING(t) ORDER BY t COLLATE \"C\"">("ordered_using_text_full");
    using A=ctdb::sql::create_table<"CREATE TABLE a(x INTEGER PRIMARY KEY)">;
    using B=ctdb::sql::create_table<"CREATE TABLE b(y INTEGER PRIMARY KEY)">;
    using NoCommon=ctdb::sql::catalog<A,B>;
    ctdb::database<NoCommon,4,4> disjoint;
    CHECK(disjoint.insert<"a">({1}));CHECK(disjoint.insert<"a">({2}));CHECK(disjoint.insert<"b">({3}));
    using Cartesian=ctdb::sql::query<"SELECT COUNT(*) AS v FROM a NATURAL JOIN b",NoCommon>;
    CHECK(run<Cartesian>(disjoint,[](auto row){CHECK(row.v==2);}));
    allocation_probe::scope allocations;
    std::size_t count{};
    CHECK(run<Star>(db,[&](auto){++count;}));CHECK(count==5);
    using Qualified=Mixed<"SELECT narrow.* FROM narrow FULL JOIN wide USING(k)">;
    static_assert(std::same_as<decltype(Qualified::result_type::k),std::optional<std::int16_t>>);
    CHECK(run<Qualified>(db,[](auto){}));
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
int main(int argc,char** argv) {
    ctdb::database<C,16,16,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; {}; INSERT INTO l VALUES(1,1,10),(2,2,20),(3,99,30),(4,NULL,40),(5,1,50); INSERT INTO r VALUES(1,10,'a'),(2,0,''),(3,10,'unused'),(9,50,'nine');",L::sql_text,R::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto r) {
                auto const value=[&] {if constexpr(requires {r.v;})return r.v;else return r.id;}();
                if constexpr(ctdb::detail::nullable_type(^^decltype(value))) {if(value)std::println("{}",*value);else std::println("");}
                else std::println("{}",value);
            }));
        };
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT JOIN r b ON a.r=b.id ORDER BY a.id">("ordered_index");
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT OUTER JOIN r b ON a.r=b.id AND b.n>0 ORDER BY a.id">("ordered_on");
        compare.template operator()<"SELECT a.id AS v FROM l a LEFT JOIN r b ON a.r=b.id WHERE b.n>0 ORDER BY a.id">("ordered_where");
        compare.template operator()<"SELECT a.id AS v FROM l a LEFT JOIN r b ON a.r=b.id WHERE b.id IS NULL ORDER BY a.id">("ordered_anti");
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT JOIN r b ON a.n=b.n ORDER BY a.id,b.id">("ordered_nested");
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT JOIN r b ON a.n<b.n ORDER BY a.id,b.id">("ordered_nonequi");
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT JOIN r b ON a.r=b.id OR b.n=10 ORDER BY a.id,b.id">("ordered_or");
        compare.template operator()<"SELECT COUNT(*) AS v FROM l a LEFT JOIN r b ON a.r=b.id">("count_all");
        compare.template operator()<"SELECT COUNT(b.id) AS v FROM l a LEFT JOIN r b ON a.r=b.id">("count_right");
        compare.template operator()<"SELECT SUM(b.n) AS v FROM l a LEFT JOIN r b ON a.r=b.id">("sum_right");
        compare.template operator()<"SELECT b.n AS v FROM l a LEFT JOIN r b ON a.r=b.id GROUP BY b.n HAVING COUNT(*)>0 ORDER BY b.n">("ordered_group");
        compare.template operator()<"SELECT DISTINCT b.id AS v FROM l a LEFT JOIN r b ON a.r=b.id ORDER BY b.id">("ordered_distinct");
        compare.template operator()<"SELECT COALESCE(length(b.label),-1) AS v FROM l a LEFT JOIN r b ON a.r=b.id ORDER BY a.id">("ordered_expression");
        compare.template operator()<"SELECT a.id AS v FROM l a LEFT JOIN r b ON a.r=b.id WHERE b.label LIKE 'a%' ORDER BY a.id">("ordered_pattern");
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT JOIN r b ON FALSE ORDER BY a.id">("ordered_false");
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT JOIN r b ON NULL ORDER BY a.id">("ordered_unknown");
        compare.template operator()<"SELECT b.r AS v FROM l a LEFT JOIN l b ON a.r=b.id ORDER BY a.id">("ordered_self");
        compare.template operator()<"SELECT b.id AS v FROM l a LEFT JOIN r b ON TRUE ORDER BY a.id,b.id LIMIT 4 OFFSET 2">("ordered_limit");

        compare.template operator()<"SELECT a.id AS v FROM l a RIGHT JOIN r b ON a.r=b.id ORDER BY b.id,a.id">("ordered_right");
        compare.template operator()<"SELECT COALESCE(a.id,100+b.id) AS v FROM l a FULL OUTER JOIN r b ON a.r=b.id ORDER BY v">("ordered_full");
        compare.template operator()<"SELECT b.label AS v FROM l a FULL JOIN r b ON a.r=b.id ORDER BY a.id,b.id">("ordered_full_right_values");
        compare.template operator()<"SELECT a.id AS v FROM l a RIGHT JOIN r b ON a.id=b.id ORDER BY b.id">("ordered_reverse_index");
        compare.template operator()<"SELECT COALESCE(a.id,b.id) AS v FROM l a FULL JOIN r b ON a.id=b.id ORDER BY v">("ordered_full_both_indexes");
        compare.template operator()<"SELECT COALESCE(a.id,100+b.id) AS v FROM l a FULL JOIN r b ON a.r=b.id AND a.n<40 ORDER BY v">("ordered_full_on");
        compare.template operator()<"SELECT COALESCE(a.id,100+b.id) AS v FROM l a FULL JOIN r b ON a.r=b.id WHERE a.id=1 ORDER BY v">("ordered_full_where");
        compare.template operator()<"SELECT b.id AS v FROM l a FULL JOIN r b ON a.r=b.id WHERE a.id IS NULL ORDER BY b.id">("ordered_full_right_only");
        compare.template operator()<"SELECT b.id AS v FROM l a RIGHT JOIN r b ON a.id=b.id WHERE a.id IS NULL ORDER BY b.id">("ordered_right_filter");
        compare.template operator()<"SELECT a.id AS v FROM l a RIGHT JOIN r b ON a.n<b.n ORDER BY b.id,a.id">("ordered_right_nonequi");
        compare.template operator()<"SELECT COALESCE(a.id,100+b.id) AS v FROM l a FULL JOIN r b ON a.r=b.id AND b.n>0 ORDER BY v">("ordered_full_reject_pair");
        compare.template operator()<"SELECT COUNT(*) AS v FROM l a FULL JOIN r b ON a.r=b.id">("ordered_full_count");
        compare.template operator()<"SELECT COUNT(a.id) AS v FROM l a FULL JOIN r b ON a.r=b.id">("ordered_full_count_left");
        compare.template operator()<"SELECT COUNT(b.id) AS v FROM l a FULL JOIN r b ON a.r=b.id">("ordered_full_count_right");
        compare.template operator()<"SELECT COUNT(*) AS v FROM l a FULL JOIN r b ON a.r=b.id GROUP BY b.id ORDER BY b.id">("ordered_full_group");
        compare.template operator()<"SELECT id AS v FROM l JOIN r USING(id) ORDER BY id">("ordered_using_inner");
        compare.template operator()<"SELECT id AS v FROM l LEFT JOIN r USING(id) ORDER BY id">("ordered_using_left");
        compare.template operator()<"SELECT id AS v FROM l RIGHT JOIN r USING(id) ORDER BY id">("ordered_using_right");
        compare.template operator()<"SELECT id AS v FROM l FULL JOIN r USING(id) ORDER BY id">("ordered_using_full");
        compare.template operator()<"SELECT id+1 AS v FROM l FULL JOIN r USING(id) WHERE id>2 ORDER BY id">("ordered_using_expression");
        compare.template operator()<"SELECT SUM(id) AS v FROM l FULL JOIN r USING(id)">("ordered_using_sum");
        compare.template operator()<"SELECT COUNT(*) AS v FROM l FULL JOIN r USING(id) GROUP BY id HAVING SUM(id)>2 ORDER BY id">("ordered_using_group");
        compare.template operator()<"SELECT l.id AS v FROM l FULL JOIN r USING(id) ORDER BY id">("ordered_using_qualified");
        compare.template operator()<"SELECT id AS v FROM l NATURAL JOIN r ORDER BY id">("ordered_natural_inner");
        compare.template operator()<"SELECT id AS v FROM l NATURAL LEFT JOIN r ORDER BY id">("ordered_natural_left");
        compare.template operator()<"SELECT id AS v FROM l NATURAL RIGHT JOIN r ORDER BY id">("ordered_natural_right");
        compare.template operator()<"SELECT id AS v FROM l NATURAL FULL JOIN r ORDER BY id,n">("ordered_natural_full");
        compare.template operator()<"SELECT id AS v FROM l FULL JOIN r USING(n,id) ORDER BY id,n">("ordered_using_multiple");
        compare.template operator()<"SELECT -id AS id FROM l FULL JOIN r USING(id) ORDER BY id">("ordered_using_output_alias");
        compare.template operator()<"SELECT SUM(id) AS id FROM l FULL JOIN r USING(id) GROUP BY id ORDER BY id">("ordered_using_group_input");
        mixed_cases(script);
        return 0;
    }
    char directory[]="/dev/shm/ctdb-left-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        std::string_view source;CHECK(db.get_table<"r">().with_key(1,[&](auto row){source=row.label;}));
        std::size_t count{};
        CHECK(run<Indexed>(db,[&](auto row) {
            ++count;
            if(row.id==3 || row.id==4)CHECK(!row.bid && !row.label);
            else {CHECK(row.bid && row.label);if(row.id==1 || row.id==5)CHECK(row.label->data()==source.data());}
        }));CHECK(count==5);
        count=0;CHECK(run<Scanned>(db,[&](auto){++count;}));CHECK(count==6);
        count=0;CHECK(run<Q<"SELECT a.id FROM l a LEFT JOIN r b ON a.r=b.id WHERE b.n>0">>(db,[&](auto row){CHECK(row.id==1 || row.id==5);++count;}));CHECK(count==2);
        CHECK(run<Q<"SELECT b.id AS v FROM l a LEFT JOIN r b ON a.r=b.id AND b.n>0 WHERE a.id=2">>(db,[](auto row){CHECK(!row.v);}));
        CHECK(run<Q<"SELECT b.id AS v FROM l a LEFT JOIN r b ON a.r=b.id WHERE a.id=$1">>(db,[](auto row){CHECK(!row.v);},{.p1=4}));
        auto invalid=run<Q<"SELECT a.id FROM l a LEFT JOIN r b ON a.r=b.id AND 1/b.n>0">>(db,[](auto){CHECK(false);});
        CHECK(!invalid && invalid.error()==ctdb::error::division_by_zero);
        CHECK(run<Q<"SELECT SUM(id) AS v FROM l FULL JOIN r USING(id) WHERE id>$1">>(db,[](auto row){CHECK(row.v==21);},{.p1=2}));
        count=0;CHECK(run<Q<"SELECT * FROM l NATURAL FULL JOIN r">>(db,[&](auto row){CHECK(row.id.has_value());++count;}));CHECK(count==8);
        ctdb::database<C,16,16,16> empty;
        CHECK(empty.insert<"l">({1,1,1}));count=0;
        CHECK(run<Indexed>(empty,[&](auto row){CHECK(!row.bid);++count;}));CHECK(count==1);
        CHECK(empty.erase<"l">(1));count=0;CHECK(run<Indexed>(empty,[&](auto){++count;}));CHECK(count==0);
        count=0;CHECK(run<Full>(db,[&](auto row){++count;if(!row.aid)CHECK(row.bid==3 || row.bid==9);if(!row.bid)CHECK(row.aid==3 || row.aid==4);}));CHECK(count==7);
        count=0;CHECK(run<Right>(db,[&](auto){++count;}));CHECK(count==5);
        CHECK(empty.insert<"r">({9,1,"orphan"}));count=0;
        CHECK(run<Full>(empty,[&](auto row){CHECK(!row.aid && row.bid==9);++count;}));CHECK(count==1);
        CHECK(empty.erase<"r">(9));CHECK(empty.insert<"l">({1,1,1}));count=0;
        CHECK(run<Full>(empty,[&](auto row){CHECK(row.aid==1 && !row.bid);++count;}));CHECK(count==1);
        count=0;CHECK(run<Right>(empty,[&](auto){++count;}));CHECK(count==0);
        count=0;CHECK(run<Q<"SELECT a.id FROM l a FULL JOIN r b ON a.r=b.id LIMIT 1">>(db,[&](auto){++count;}));CHECK(count==1);
        CHECK(run<Q<"SELECT COUNT(*) AS v FROM l a FULL JOIN r b ON TRUE">>(db,[](auto row){CHECK(row.v==20);}));
        CHECK(run<Q<"SELECT COUNT(*) AS v FROM l a FULL JOIN r b ON FALSE">>(db,[](auto row){CHECK(row.v==9);}));
        CHECK(run<Q<"SELECT COUNT(*) AS v FROM l a FULL JOIN r b ON a.n<b.n">>(db,[](auto row){CHECK(row.v==8);}));
        auto full_error=run<Q<"SELECT a.id FROM l a FULL JOIN r b ON a.r=b.id AND 1/b.n>0">>(db,[](auto){CHECK(false);});
        CHECK(!full_error && full_error.error()==ctdb::error::division_by_zero);
        std::array<Indexed::workspace_type,1> short_work;
        auto shortage=Indexed{}.execute(db.view(),[](auto){CHECK(false);},short_work);
        CHECK(!shortage && shortage.error()==ctdb::error::workspace_exhausted);
        ctdb::transactional_database<C,16384,16,16,16> wal;CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
        using Insert=S<"INSERT INTO o(id,label) SELECT a.id,b.label FROM l a LEFT JOIN r b ON a.r=b.id RETURNING id,label">;
        Insert::workspace<32> insert;count=0;
        CHECK(Insert{}.execute(wal,{},insert,[&](auto row){if(row.id==3 || row.id==4)CHECK(!row.label);++count;}));CHECK(count==5);
        using Cte=S<"WITH changed AS (UPDATE r SET n=n+1 WHERE id=1 RETURNING id,label) SELECT a.id,b.label FROM l a LEFT JOIN changed b ON a.r=b.id ORDER BY a.id">;
        Cte::workspace<32> cte;count=0;
        CHECK(Cte{}.execute(wal,{},cte,[&](auto row){if(row.id==1 || row.id==5)CHECK(row.label=="a");else CHECK(!row.label);++count;}));CHECK(count==5);
        using UsingCte=S<"WITH changed AS (UPDATE r SET n=n RETURNING id,label) SELECT id FROM l FULL JOIN changed USING(id) ORDER BY id">;
        UsingCte::workspace<32> using_cte;count=0;
        CHECK(UsingCte{}.execute(wal,{},using_cte,[&](auto){++count;}));CHECK(count==6);
        using Rollback=S<"WITH changed AS (UPDATE r SET n=n+1 WHERE id=1 RETURNING id) SELECT a.id FROM l a LEFT JOIN r b ON a.r=b.id AND 1/b.n>0">;
        Rollback::workspace<32> rollback;
        auto failed=Rollback{}.execute(wal,{},rollback,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
        CHECK(wal.get_table<"r">().with_key(1,[](auto row){CHECK(row.n==11);}));
        using FullInsert=S<"INSERT INTO o(id,label) SELECT 100+b.id AS id,b.label FROM l a FULL JOIN r b ON a.r=b.id WHERE a.id IS NULL RETURNING id">;
        FullInsert::workspace<32> full_insert;count=0;
        CHECK(FullInsert{}.execute(wal,{},full_insert,[&](auto row){CHECK(row.id==103 || row.id==109);++count;}));CHECK(count==2);
        using RightCte=S<"WITH changed AS (UPDATE r SET n=n+1 WHERE id=9 RETURNING id,label) SELECT a.id,b.label FROM l a RIGHT JOIN changed b ON a.r=b.id">;
        RightCte::workspace<32> right_cte;count=0;
        CHECK(RightCte{}.execute(wal,{},right_cte,[&](auto row){CHECK(!row.id && row.label=="nine");++count;}));CHECK(count==1);
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"o">().with_key(3,[](auto row){CHECK(!row.label);}));CHECK(wal.close());
    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
