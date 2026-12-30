#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"string line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,c CHAR(4),n INTEGER)",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,16> work;
    return Query{}.execute(db.view(),params,out,work);
}
using Params=Q<"SELECT left(btrim($1),$2) AS v FROM t WHERE id=1">;
static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<std::string_view>>);
static_assert(std::same_as<decltype(Params::parameters::p2),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Q<"SELECT length(c) AS v FROM t">::result_type::v),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Q<"SELECT left(c,2) AS v FROM t">::result_type::v),std::optional<std::string_view>>);
using Different=Q<"SELECT SUM(length(v))+SUM(octet_length(v)) AS v FROM t">;
static_assert(Different::plan.reduction_count==2);
using SubParams=Q<"SELECT substr($1,$2,$3) AS v FROM t WHERE id=1">;
static_assert(std::same_as<decltype(SubParams::parameters::p3),std::optional<std::int32_t>>);
using DistinctSubstrings=Q<"SELECT SUM(length(substr(v,1,1)))+SUM(length(substr(v,1,2))) AS v FROM t">;
static_assert(DistinctSubstrings::plan.reduction_count==2);
using Concatenated=Q<"SELECT v||$1 AS v FROM t WHERE id=1">;
static_assert(std::same_as<decltype(Concatenated::parameters::p1),std::optional<std::string_view>>);
int main(int argc,char** argv) {
    {
        allocation_probe::scope allocations;
        using Empty=C;ctdb::table<T::row_type,4> empty;
        using Literals=ctdb::sql::query<"SELECT repeat('é',3) AS v,repeat('x',0) AS z,repeat('x',-2147483648) AS neg,repeat(NULL,2) AS nul,repeat('x',NULL) AS cnt,repeat('',2147483647) AS empty",Empty>;
        CHECK(Literals{}.execute(ctdb::sql::bind<Empty>(empty),[](auto row){
            CHECK(row.v=="ééé" && row.z.empty() && row.neg.empty() && !row.nul && !row.cnt && row.empty.empty());
        }));
        using Nested=ctdb::sql::query<"SELECT char_length(repeat('é',3)) AS n WHERE repeat('ab',2)='abab'",Empty>;
        unsigned count{};CHECK(Nested{}.execute(ctdb::sql::bind<Empty>(empty),[&](auto row){CHECK(row.n==3);++count;}));CHECK(count==1);
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }

    ctdb::database<C,16> db;
    CHECK(db.insert<"t">({1,"  é😊abc  ","a",2}));
    CHECK(db.insert<"t">({2,"xyzéé","é",-2}));
    CHECK(db.insert<"t">({3,"","    ",INT32_MIN}));
    CHECK(db.insert<"t">({4,{},{},{}}));
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES(1,'  é😊abc  ','a',2),(2,'xyzéé','é',-2),(3,'','    ',-2147483648),(4,NULL,NULL,NULL);",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else CHECK(run<Q<SQL>>(db,[](auto r){
                if constexpr(ctdb::detail::nullable_type(^^decltype(r.v))) {if(r.v)std::println("{}",*r.v);else std::println("");}
                else std::println("{}",r.v);
            }));
            std::println("{}CASE type_{}",script?"\\echo ":"",name);
            if(script)std::println("SELECT pg_typeof((SELECT v FROM ({}) q LIMIT 1))::text;",SQL.view());
            else {
                using Value=ctdb::detail::scalar_t<decltype(Q<SQL>::result_type::v)>;
                if constexpr(std::same_as<Value,std::string_view>)std::println("text");
                else if constexpr(std::same_as<Value,std::int64_t>)std::println("bigint");
                else {static_assert(std::same_as<Value,std::int32_t>);std::println("integer");}
            }
        };
        compare.template operator()<"SELECT character_length(v) AS v FROM t ORDER BY id">("ordered_length");
        compare.template operator()<"SELECT octet_length(v) AS v FROM t ORDER BY id">("ordered_octets");
        compare.template operator()<"SELECT bit_length(v) AS v FROM t ORDER BY id">("ordered_bits");
        compare.template operator()<"SELECT char_length(c) AS v FROM t ORDER BY id">("ordered_char_length");
        compare.template operator()<"SELECT octet_length(c) AS v FROM t ORDER BY id">("ordered_char_octets");
        compare.template operator()<"SELECT bit_length(c) AS v FROM t ORDER BY id">("ordered_char_bits");
        compare.template operator()<"SELECT left(v,n) AS v FROM t ORDER BY id">("ordered_left");
        compare.template operator()<"SELECT right(v,n) AS v FROM t ORDER BY id">("ordered_right");
        compare.template operator()<"SELECT btrim(v) AS v FROM t ORDER BY id">("ordered_trim");
        compare.template operator()<"SELECT ltrim(v,' é😊') AS v FROM t ORDER BY id">("ordered_ltrim");
        compare.template operator()<"SELECT rtrim(v,' cé') AS v FROM t ORDER BY id">("ordered_rtrim");
        compare.template operator()<"SELECT strpos(v,'é') AS v FROM t ORDER BY id">("ordered_strpos");
        compare.template operator()<"SELECT POSITION('abc' IN v) AS v FROM t ORDER BY id">("ordered_position");
        compare.template operator()<"SELECT TRIM(BOTH 'éxyz' FROM v) AS v FROM t ORDER BY id">("ordered_sqltrim");
        compare.template operator()<"SELECT right(c,2) AS v FROM t ORDER BY id">("ordered_char_slice");
        compare.template operator()<"SELECT length(left(btrim(v),2))+octet_length(right(v,1)) AS v FROM t ORDER BY id">("ordered_nested");
        compare.template operator()<"SELECT SUM(length(v)) FILTER(WHERE strpos(v,'é')>0) AS v FROM t">("sum");
        compare.template operator()<"SELECT length(v) AS v FROM t GROUP BY length(v) HAVING COUNT(*)>0 ORDER BY length(v)">("ordered_group");
        compare.template operator()<"SELECT SUBSTRING(v FROM n) AS v FROM t ORDER BY id">("ordered_substring_from");
        compare.template operator()<"SELECT SUBSTRING(v FROM n FOR 3) AS v FROM t ORDER BY id">("ordered_substring_both");
        compare.template operator()<"SELECT SUBSTRING(v FOR 3) AS v FROM t ORDER BY id">("ordered_substring_for");
        compare.template operator()<"SELECT SUBSTRING(v FOR 3 FROM n) AS v FROM t ORDER BY id">("ordered_substring_reordered");
        compare.template operator()<"SELECT SUBSTRING(v FROM 1 FOR NULL) AS v FROM t ORDER BY id">("ordered_substring_null_length");
        compare.template operator()<"SELECT substr(v,0,3) AS v FROM t ORDER BY id">("ordered_substr_zero");
        compare.template operator()<"SELECT substr(v,2,2147483647) AS v FROM t ORDER BY id">("ordered_substr_huge");
        compare.template operator()<"SELECT substr(c,1,4) AS v FROM t ORDER BY id">("ordered_substr_char");
        compare.template operator()<"SELECT split_part(v,'é',n) AS v FROM t ORDER BY id">("ordered_split_unicode");
        compare.template operator()<"SELECT split_part(v,'',-1) AS v FROM t ORDER BY id">("ordered_split_empty");
        compare.template operator()<"SELECT split_part('aaa','aa',-1) AS v FROM t WHERE id=1">("ordered_split_overlap");
        compare.template operator()<"SELECT split_part(v,'é',-2147483648) AS v FROM t ORDER BY id">("ordered_split_intmin");
        compare.template operator()<"SELECT split_part(v,'é',NULL) AS v FROM t ORDER BY id">("ordered_split_null");
        compare.template operator()<"SELECT substr(split_part(v,'é',1),2,3) AS v FROM t ORDER BY id">("ordered_split_nested");
        compare.template operator()<"SELECT substr(v,1,2) AS v FROM t GROUP BY substr(v,1,2) HAVING COUNT(*)>0 ORDER BY substr(v,1,2) COLLATE \"C\"">("ordered_substring_group");
        compare.template operator()<"SELECT SUM(length(substr(v,2,2))) AS v FROM t">("ordered_substring_aggregate");
        compare.template operator()<"SELECT substr('abc',-2147483648,2147483647) AS v FROM t WHERE id=1">("substring_minimum");
        compare.template operator()<"SELECT substr('abc',2147483647,2147483647) AS v FROM t WHERE id=1">("substring_maximum");
        compare.template operator()<"SELECT substr(NULL,1,-1) AS v FROM t WHERE id=1">("substring_strict_null");
        compare.template operator()<"SELECT split_part(NULL,':',0) AS v FROM t WHERE id=1">("split_strict_null");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-strings-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        CHECK(run<Concatenated>(db,[](auto r){CHECK(r.v=="  é😊abc  !");},{.p1="!"}));
        std::array<char,257> oversized{};oversized.fill('x');
        auto too_long=run<Concatenated>(db,[](auto){CHECK(false);},{.p1=std::string_view(oversized.data(),oversized.size())});
        CHECK(!too_long && too_long.error()==ctdb::error::text_too_long);
        auto invalid_concat=run<Concatenated>(db,[](auto){CHECK(false);},{.p1=std::string_view("\x80",1)});
        CHECK(!invalid_concat && invalid_concat.error()==ctdb::error::invalid_text_encoding);
        CHECK(run<Q<"SELECT v||':'||c AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v=="  é😊abc  :a");}));
        CHECK(run<Q<"SELECT 'a'||'b'||'c' AS v">>(db,[](auto r){CHECK(r.v=="abc");}));
        CHECK(run<Q<"SELECT 'four: '||2+2 AS v">>(db,[](auto r){CHECK(r.v=="four: 4");}));
        CHECK(run<Q<"SELECT n||':'||v AS v FROM t WHERE id=2">>(db,[](auto r){CHECK(r.v=="-2:xyzéé");}));
        CHECK(run<Q<"SELECT CHAR(20) 'characters'||' and text' AS v">>(db,[](auto r){CHECK(r.v=="characters and text");}));
        CHECK(run<Q<"SELECT v||c AS v FROM t WHERE id=4">>(db,[](auto r){CHECK(!r.v);}));
        CHECK(run<Q<"SELECT id FROM t WHERE v||'!'='xyzéé!'">>(db,[](auto r){CHECK(r.id==2);}));
        CHECK(run<Q<"SELECT length(v||'!') AS v FROM t WHERE id=2">>(db,[](auto r){CHECK(r.v==6);}));
        CHECK(run<Q<"SELECT c||v AS v FROM t WHERE id=2">>(db,[](auto r){CHECK(r.v=="éxyzéé");}));
        std::size_t concatenated_groups{};
        CHECK(run<Q<"SELECT COUNT(*) AS n FROM t GROUP BY v||'!'">>(db,[&](auto r){CHECK(r.n==1);++concatenated_groups;}));
        CHECK(concatenated_groups==4);
        CHECK(run<Params>(db,[](auto r){CHECK(r.v=="é😊");},{.p1=" é😊x ",.p2=2}));
        CHECK(run<Params>(db,[](auto r){CHECK(!r.v);},{.p1={},.p2=2}));
        CHECK(run<Q<"SELECT TRIM(LEADING FROM v) AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v=="é😊abc  ");}));
        CHECK(run<Q<"SELECT TRIM(TRAILING FROM v) AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v=="  é😊abc");}));
        CHECK(run<Q<"SELECT btrim(v,'') AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v=="  é😊abc  ");}));
        std::string_view source;
        CHECK(db.get_table<"t">().with_key(1,[&](auto r){source=*r.v;}));
        CHECK(run<Q<"SELECT left(btrim(v),2) AS v FROM t WHERE id=1">>(db,[&](auto r){CHECK(r.v->data()==source.data()+2 && r.v=="é😊");}));
        CHECK(run<Q<"SELECT right(v,-2147483648) AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v=="");}));
        CHECK(run<Q<"SELECT left(v,2147483647) AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v=="  é😊abc  ");}));
        CHECK(run<Q<"SELECT strpos(v,'😊') AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v==4);}));
        CHECK(run<Q<"SELECT length(v) AS v FROM t WHERE left(v,2)='xy'">>(db,[](auto r){CHECK(r.v==5);}));
        CHECK(run<Q<"SELECT length(a.v) AS v FROM t a JOIN t b ON a.id=b.id WHERE b.id=1">>(db,[](auto r){CHECK(r.v==9);}));
        CHECK(run<Q<"SELECT left('abc',(-1)::smallint) AS v FROM t WHERE id=1">>(db,[](auto r){CHECK(r.v=="ab");}));
        CHECK(run<SubParams>(db,[&](auto r){CHECK(r.v=="é😊" && r.v->data()==source.data()+2);},{.p1=source,.p2=3,.p3=2}));
        CHECK(run<SubParams>(db,[](auto r){CHECK(!r.v);},{.p1=source,.p2=1,.p3={}}));
        auto negative=run<Q<"SELECT substr(v,1,n) AS v FROM t">>(db,[](auto){CHECK(false);});
        CHECK(!negative && negative.error()==ctdb::error::substring_error);
        auto zero=run<Q<"SELECT split_part(v,'é',id-2) AS v FROM t">>(db,[](auto){CHECK(false);});
        CHECK(!zero && zero.error()==ctdb::error::invalid_parameter);
        CHECK(run<Q<"SELECT CASE WHEN n>0 THEN substr(v,1,n) ELSE NULL END AS v FROM t">>(db,[](auto){}));
        CHECK(run<Q<"SELECT split_part(v,'é',2) AS v FROM t WHERE id=1">>(db,[&](auto r){CHECK(r.v=="😊abc  " && r.v->data()==source.data()+4);}));
        CHECK(run<Q<"SELECT substr('abc',1,COUNT(*)::integer) AS v FROM t">>(db,[](auto r){CHECK(r.v=="abc");}));
        CHECK(db.insert<"t">({5,std::string_view("\xc0\xaf",2),"a",1}));
        auto invalid=run<Q<"SELECT length(v) AS v FROM t">>(db,[](auto){CHECK(false);});
        CHECK(!invalid && invalid.error()==ctdb::error::invalid_text_encoding);
        CHECK(run<Q<"SELECT CASE WHEN id=5 THEN 0 ELSE length(v) END AS v FROM t">>(db,[](auto){}));
        auto bad_set=run<Q<"SELECT btrim(v,$1) AS v FROM t WHERE id=1">>(db,[](auto){CHECK(false);},{.p1=std::string_view("\x80",1)});
        CHECK(!bad_set && bad_set.error()==ctdb::error::invalid_text_encoding);
        auto bad_child=run<Q<"SELECT left(v,1/(id-id)) AS v FROM t WHERE id=4">>(db,[](auto){CHECK(false);});
        CHECK(!bad_child && bad_child.error()==ctdb::error::division_by_zero);
        ctdb::transactional_database<C,8192,16> wal;
        CHECK(wal.create(path.data()));CHECK(wal.begin());
        CHECK(wal.insert<"t">({1,"  é😊abc  ","a",2}));CHECK(wal.insert<"t">({2,std::string_view("\xc0\xaf",2),"a",1}));CHECK(wal.commit());
        using Bad=S<"UPDATE t SET v=left(v,n) RETURNING v">;Bad::workspace<16> bad;
        auto result=Bad{}.execute(wal,{},bad,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==ctdb::error::invalid_text_encoding);
        CHECK(wal.get_table<"t">().with_key(1,[](auto r){CHECK(r.v=="  é😊abc  ");}));
        using Good=S<"WITH changed AS (UPDATE t SET v=left(btrim(v),n) WHERE id=1 RETURNING v) SELECT length(v) AS v FROM changed">;
        Good::workspace<16> good;CHECK(Good{}.execute(wal,{},good,[](auto r){CHECK(r.v==2);}));
        using Insert=S<"INSERT INTO t(id,v) VALUES(3,right('é😊x',-1)) RETURNING length(v) AS v">;
        Insert::workspace<16> insert;CHECK(Insert{}.execute(wal,{},insert,[](auto r){CHECK(r.v==2);}));
        using Delete=S<"DELETE FROM t WHERE id=3 RETURNING left(v,1) AS v">;
        Delete::workspace<16> erase;CHECK(Delete{}.execute(wal,{},erase,[](auto r){CHECK(r.v=="😊");}));
        using SubInsert=S<"INSERT INTO t(id,v,n) VALUES(3,split_part('x:é😊:z',':',2),2) RETURNING substr(v,2,1) AS v">;
        SubInsert::workspace<16> sub_insert;CHECK(SubInsert{}.execute(wal,{},sub_insert,[](auto r){CHECK(r.v=="😊");}));
        using FailLength=S<"UPDATE t SET v=substr(v,1,2-id) WHERE id<>2 RETURNING v">;
        FailLength::workspace<16> fail_length;
        auto bad_length=FailLength{}.execute(wal,{},fail_length,[](auto){CHECK(false);});
        CHECK(!bad_length && bad_length.error().record==ctdb::error::substring_error);
        CHECK(wal.get_table<"t">().with_key(1,[](auto r){CHECK(r.v=="é😊");}));
        using SubCte=S<"WITH changed AS (UPDATE t SET v=substr(v,2,1) WHERE id=3 RETURNING v) SELECT split_part(v,'x',1) AS v FROM changed">;
        SubCte::workspace<16> sub_cte;CHECK(SubCte{}.execute(wal,{},sub_cte,[](auto r){CHECK(r.v=="😊");}));
        using SplitDelete=S<"DELETE FROM t WHERE id=3 RETURNING split_part(v,'x',-1) AS v">;
        SplitDelete::workspace<16> split_delete;CHECK(SplitDelete{}.execute(wal,{},split_delete,[](auto r){CHECK(r.v=="😊");}));
        using ConcatenateUpdate=S<"UPDATE t SET v=v||'!' WHERE id=1 RETURNING v">;
        ConcatenateUpdate::workspace<16> concatenate_update;
        CHECK(ConcatenateUpdate{}.execute(wal,{},concatenate_update,[](auto r){CHECK(r.v=="é😊!");}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"t">().with_key(1,[](auto r){CHECK(r.v=="é😊!");}));CHECK(wal.close());
    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
