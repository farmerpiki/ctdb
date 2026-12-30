#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"varchar line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v VARCHAR(4),u CHARACTER VARYING,c CHAR(4),txt TEXT)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
using Changed=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v VARCHAR(3),u CHARACTER VARYING,c CHAR(4),txt TEXT)",32>;
static_assert(ctdb::detail::disk::schema_id<C>()!=ctdb::detail::disk::schema_id<ctdb::sql::catalog<Changed>>());
static_assert(ctdb::varchar_view("a ")!=ctdb::varchar_view("a"));
static_assert(ctdb::character_view("a ")==ctdb::character_view("a"));
using Narrow=Q<"SELECT v::varchar(1) AS v FROM t">;
static_assert(ctdb::detail::text_capacity(^^Narrow::result_type::v)==4);
static_assert(std::same_as<decltype(Narrow::result_type::v),std::optional<ctdb::varchar_view>>);
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,"a","a ","a","a "}));
    CHECK(db.template insert<"t">({2,"a ","a","a ","a"}));
    CHECK(db.template insert<"t">({3,"é🙂","é🙂x","é","é🙂x"}));
    CHECK(db.template insert<"t">({4,"","","",""}));
    CHECK(db.template insert<"t">({5,{},{},{},{}}));
    CHECK(db.template insert<"t">({6,"abcd   ","abcd ","abcd","abcd "}));
}
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,32> work;
    return Query{}.execute(db.view(),params,out,work);
}
void emit(auto const& row) {
    bool first=true;
    template for(constexpr auto member:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
        if(!first)std::print("|");
        first=false;
        auto scalar=[](auto const& value) {
            using V=std::remove_cvref_t<decltype(value)>;
            if constexpr(std::same_as<V,bool>)std::print("{}",value?"t":"f");
            else if constexpr(ctdb::detail::borrowed_text_type(^^V))std::print("{}",ctdb::detail::raw_text(value));
            else std::print("{}",value);
        };
        auto const& value=row.[:member:];
        if constexpr(ctdb::detail::nullable_type(std::meta::type_of(member))) {if(value)scalar(*value);}
        else scalar(value);
    }
    std::println("");
}
int main(int argc,char** argv) {
    ctdb::database<C,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES (1,'a','a ','a','a '),(2,'a ','a','a ','a'),(3,'é🙂','é🙂x','é','é🙂x'),(4,'','','',''),(5,NULL,NULL,NULL,NULL),(6,'abcd   ','abcd ','abcd','abcd ');",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            std::size_t rows{};
            if(!script)CHECK(run<Q<SQL>>(db,[&](auto row){++rows;emit(row);}));
            std::println("{}CASE {}_types",script?"\\echo ":"",name);
            using Row=typename Q<SQL>::result_type;
            constexpr auto members=std::define_static_array(ctdb::detail::members<Row>());
            if(script) {
                std::print("SELECT ");
                template for(constexpr auto i:std::views::iota(std::size_t{},members.size())) {
                    if constexpr(i)std::print(",");
                    std::print("pg_typeof(c{})::oid",i);
                }
                std::print(" FROM ({}) AS typed(",SQL.view());
                template for(constexpr auto i:std::views::iota(std::size_t{},members.size())) {
                    if constexpr(i)std::print(",");
                    std::print("c{}",i);
                }
                std::println(") LIMIT 1;");
            } else if(rows) {
                template for(constexpr auto i:std::views::iota(std::size_t{},members.size())) {
                    if constexpr(i)std::print("|");
                    std::print("{}",postgres_oid(std::meta::type_of(members[i])));
                }
                std::println("");
            }
        };
        compare.template operator()<"SELECT * FROM t ORDER BY id">("ordered_rows");
        compare.template operator()<"SELECT id,v,LENGTH(v),OCTET_LENGTH(v) FROM t ORDER BY id">("ordered_lengths");
        compare.template operator()<"SELECT id FROM t WHERE v='a' ORDER BY id">("ordered_equal");
        compare.template operator()<"SELECT id FROM t WHERE v='a ' ORDER BY id">("ordered_spaces");
        compare.template operator()<"SELECT id FROM t WHERE v COLLATE \"C\" > 'a' ORDER BY id">("ordered_compare");
        compare.template operator()<"SELECT id FROM t WHERE v LIKE 'a%' ORDER BY id">("ordered_like");
        compare.template operator()<"SELECT id FROM t WHERE v IN('a','a ') ORDER BY id">("ordered_in");
        compare.template operator()<"SELECT id,v::text,v::varchar FROM t ORDER BY id">("ordered_cast");
        compare.template operator()<"SELECT id,v::varchar(1),CAST(u AS CHARACTER VARYING(2)) FROM t ORDER BY id">("ordered_truncate");
        compare.template operator()<"SELECT id,c::varchar,c::varchar(1) FROM t ORDER BY id">("ordered_char_cast");
        compare.template operator()<"SELECT TRUE::varchar(2),FALSE::varchar(3),NULL::varchar(1)">("bool_cast");
        compare.template operator()<"SELECT 'abc   '::varchar(2),''::varchar(1),VARCHAR 'xyz'">("literal_cast");
        compare.template operator()<"SELECT id,COALESCE(v,'x'),NULLIF(v,'a'),CASE WHEN id=1 THEN v ELSE u END FROM t ORDER BY id">("ordered_conditionals");
        compare.template operator()<"SELECT id,GREATEST(v,u) FROM t ORDER BY id">("ordered_extrema");
        compare.template operator()<"SELECT MIN(v),MAX(v) FROM t">("aggregate_extrema");
        compare.template operator()<"SELECT v,COUNT(*) FROM t GROUP BY v ORDER BY v COLLATE \"C\" NULLS FIRST">("ordered_groups");
        compare.template operator()<"SELECT DISTINCT v FROM t">("distinct");
        compare.template operator()<"SELECT id,LEFT(v,1),SUBSTRING(v FROM 2),TRIM(v),POSITION('a' IN v) FROM t ORDER BY id">("ordered_functions");
        compare.template operator()<"SELECT id,COALESCE(v,txt),COALESCE(txt,v),COALESCE(v,c),COALESCE(c,v) FROM t ORDER BY id">("ordered_mixed");
        compare.template operator()<"SELECT id FROM t WHERE v=txt ORDER BY id">("ordered_text_equal");
        compare.template operator()<"SELECT a.id,b.id FROM t a JOIN t b ON a.v=b.v ORDER BY a.id,b.id">("ordered_join");
        compare.template operator()<"SELECT v::varchar(1),COUNT(*) FROM t GROUP BY v::varchar(1) ORDER BY v::varchar(1) COLLATE \"C\" NULLS FIRST">("ordered_cast_group");
        compare.template operator()<"SELECT id,NULLIF(v,u),NULLIF(c,v),NULLIF(v,c) FROM t ORDER BY id">("ordered_nullif_mixed");
        compare.template operator()<"SELECT ANY_VALUE(v),MIN(v::varchar(1)),MAX(v::varchar(2)) FROM t WHERE id=3">("typed_aggregates");
        compare.template operator()<"SELECT id FROM t WHERE v=c ORDER BY id">("ordered_char_equal");
        compare.template operator()<"SELECT id,GREATEST(v,c),GREATEST(c,v) FROM t ORDER BY id">("ordered_char_extrema");
        return 0;
    }
    allocation_probe::scope allocations;
    CHECK(!db.insert<"t">({7,"abcde",{},{},{}}));
    CHECK(!db.insert<"t">({7,"abcd\t",{},{},{}}));
    CHECK(!db.insert<"t">({7,std::string_view("\xff",1),{},{},{}}));
    CHECK(db.get_table<"t">().with_key(6,[](auto row){CHECK(row.v->raw()=="abcd");}));
    using Params=Q<"SELECT id FROM t WHERE v=$1 ORDER BY id">;
    std::size_t seen{};CHECK(run<Params>(db,[&](auto row){++seen;CHECK(row.id==2);},{.p1=ctdb::varchar_view("a ")}));CHECK(seen==1);
    char directory[]="/dev/shm/ctdb-varchar-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        ctdb::transactional_database<C,16384,16> wal;CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
        using Update=S<"UPDATE t SET v=u WHERE id=3 RETURNING v">;
        Update::workspace<8> work;
        CHECK(Update{}.execute(wal,{},work,[](auto row){CHECK(row.v->raw()=="é🙂x");}));
        using Bad=S<"UPDATE t SET v='badly' RETURNING v">;
        Bad::workspace<8> bad;auto result=Bad{}.execute(wal,{},bad,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==ctdb::error::text_too_long);
        using Cast=S<"UPDATE t SET v='abcdef'::varchar(4) WHERE id=1 RETURNING v">;
        Cast::workspace<8> cast;
        CHECK(Cast{}.execute(wal,{},cast,[](auto row){CHECK(row.v->raw()=="abcd");}));
        using Chain=S<"WITH removed AS(DELETE FROM t WHERE id=2 RETURNING id,v) INSERT INTO t(id,v,c,txt) SELECT id+10,v,v,v FROM removed RETURNING v,c,txt">;
        Chain::workspace<8> chain;
        CHECK(Chain{}.execute(wal,{},chain,[](auto row){CHECK(row.v->raw()=="a " && row.c->raw()=="a   " && row.txt=="a ");}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"t">().with_key(12,[](auto row){CHECK(row.v->raw()=="a ");}));
        CHECK(wal.get_table<"t">().with_key(3,[](auto row){CHECK(row.v->raw()=="é🙂x");}));
        CHECK(wal.close());
    }
    CHECK(::unlink(path.data())==0);
    {
        ctdb::persistent_database<C,16> snapshot;seed(snapshot);
        CHECK(snapshot.checkpoint(path.data()));CHECK(snapshot.erase<"t">(2));CHECK(snapshot.restore(path.data()));
        CHECK(snapshot.get_table<"t">().with_key(2,[](auto row){CHECK(row.v->raw()=="a ");}));
        CHECK(snapshot.get_table<"t">().with_key(6,[](auto row){CHECK(row.v->raw()=="abcd");}));
    }
    CHECK(::unlink(path.data())==0);
    using Defaults=ctdb::sql::create_table<"CREATE TABLE d(id INTEGER PRIMARY KEY,v VARCHAR(1) DEFAULT 'a    ')",1>;
    static_assert(ctdb::detail::character_width(^^Defaults::row_type::v)==1);
    {
        using DC=ctdb::sql::catalog<Defaults>;
        ctdb::transactional_database<DC,128,4> defaults;CHECK(defaults.create(path.data()));
        using Insert=ctdb::sql::statement<"INSERT INTO d(id) VALUES(1) RETURNING v",DC>;
        Insert::workspace<1> work;
        CHECK(Insert{}.execute(defaults,{},work,[](auto row){CHECK(row.v->raw()=="a");}));
        CHECK(defaults.begin());
        CHECK(defaults.insert<"d">({2,"a                                                                                                                                                                                                        "}));
        CHECK(defaults.commit());CHECK(defaults.close());CHECK(defaults.open(path.data()));
        CHECK(defaults.get_table<"d">().with_key(2,[](auto row){CHECK(row.v->raw()=="a");}));
        CHECK(defaults.close());
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
    using Tiny=ctdb::sql::create_table<"CREATE TABLE tiny(id INTEGER PRIMARY KEY,v VARCHAR(4),u VARCHAR)",4>;
    ctdb::database<ctdb::sql::catalog<Tiny>,4> tiny;
    CHECK(tiny.insert<"tiny">({1,"éé","éé"}));
    auto oversized=tiny.insert<"tiny">({2,"é🙂",""});
    CHECK(!oversized && oversized.error()==ctdb::error::text_too_long);
    CHECK(tiny.insert<"tiny">({2,"abcd     ",""}));
    using CastParameter=Q<"SELECT $1::text::varchar AS v">;
    auto invalid=run<CastParameter>(db,[](auto){CHECK(false);},{.p1=std::string_view("\xff",1)});
    CHECK(!invalid && invalid.error()==ctdb::error::invalid_text_encoding);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
