#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"pattern line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,p TEXT,e TEXT,hit BOOLEAN)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,"a%b","a!%b","!",false}));
    CHECK(db.template insert<"t">({2,"ABC","a%","",false}));
    CHECK(db.template insert<"t">({3,"é_🙂","é🙂_%","🙂",false}));
    CHECK(db.template insert<"t">({4,"abc","a%",{},false}));
    CHECK(db.template insert<"t">({5,{},"a%","!",false}));
    CHECK(db.template insert<"t">({6,"abc",{},"!",false}));
}
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,64> work;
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
        if(script)std::println("{}; INSERT INTO t VALUES(1,'a%b','a!%b','!',false),(2,'ABC','a%','',false),(3,'é_🙂','é🙂_%','🙂',false),(4,'abc','a%',NULL,false),(5,NULL,'a%','!',false),(6,'abc',NULL,'!',false);",T::sql_text);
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
        compare.template operator()<R"SQL(SELECT id,v LIKE p ESCAPE e,v NOT LIKE p ESCAPE e FROM t ORDER BY id)SQL">("ordered_dynamic");
        compare.template operator()<R"SQL(SELECT id,v ILIKE p ESCAPE e,v NOT ILIKE p ESCAPE e FROM t ORDER BY id)SQL">("ordered_ilike");
        compare.template operator()<R"SQL(SELECT id,v COLLATE "C" ~~ p,v !~~ p,v ~~* p,v !~~* p FROM t ORDER BY id)SQL">("ordered_operators");
        compare.template operator()<R"SQL(SELECT id,v LIKE p ESCAPE COALESCE(e,'!') FROM t ORDER BY id)SQL">("ordered_coalesce");
        compare.template operator()<R"SQL(SELECT id,v ILIKE p ESCAPE CASE WHEN id=2 THEN '' ELSE e END FROM t ORDER BY id)SQL">("ordered_case");
        compare.template operator()<R"SQL(SELECT id,v LIKE p ESCAPE LEFT(e,1) FROM t ORDER BY id)SQL">("ordered_slice");
        compare.template operator()<R"SQL(SELECT id,v LIKE p ESCAPE e::varchar(1) FROM t ORDER BY id)SQL">("ordered_cast");
        compare.template operator()<R"SQL(SELECT id FROM t WHERE v LIKE p ESCAPE e ORDER BY id)SQL">("ordered_where");
        compare.template operator()<R"SQL(SELECT id FROM t WHERE v !~~* 'z%' ORDER BY id)SQL">("ordered_operator_where");
        compare.template operator()<R"SQL(SELECT a.id,b.id FROM t a JOIN t b ON a.v LIKE b.p ESCAPE b.e ORDER BY a.id,b.id)SQL">("ordered_join");
        compare.template operator()<R"SQL(SELECT COUNT(*) FILTER(WHERE v LIKE p ESCAPE e),COUNT(*) FILTER(WHERE v ILIKE p ESCAPE e) FROM t)SQL">("aggregate_filter");
        compare.template operator()<R"SQL(SELECT e,v,p,v LIKE p ESCAPE e,COUNT(*) FROM t GROUP BY e,v,p ORDER BY e COLLATE "C",v COLLATE "C",p COLLATE "C")SQL">("ordered_group");
        compare.template operator()<R"SQL(SELECT 'a%b' LIKE 'a!%b' ESCAPE MIN(e) FROM t WHERE id=1)SQL">("aggregate_escape");
        compare.template operator()<R"SQL(SELECT COUNT(*) FROM t HAVING 'a%b' LIKE 'a!%b' ESCAPE MIN(e))SQL">("aggregate_having");
        compare.template operator()<R"SQL(SELECT 'abc' LIKE 'a%' ESCAPE NULL,'abc' NOT LIKE 'a%' ESCAPE NULL)SQL">("null_escape");
        compare.template operator()<R"SQL(SELECT 'a%b' LIKE 'a%b' ESCAPE COALESCE(NULL,''),'a%b' LIKE 'a!%b' ESCAPE NULLIF('!','?'))SQL">("empty_escape");
        compare.template operator()<R"SQL(SELECT 'abc' ~~ 'a%' = TRUE,NOT 'abc' !~~* 'A%',('abc' ~~ 'a%') IS TRUE)SQL">("operator_precedence");
        compare.template operator()<R"SQL(SELECT id FROM t ORDER BY id LIMIT CASE WHEN 'a%b' LIKE 'a!%b' ESCAPE LEFT('!x',1) THEN 2 ELSE 1 END)SQL">("ordered_pagination");
        compare.template operator()<R"SQL(VALUES ('a%b' LIKE 'a!%b' ESCAPE LEFT('!x',1)),('abc' ~~* 'A%'))SQL">("values");
        compare.template operator()<"SELECT COUNT(DISTINCT id) FILTER(WHERE v LIKE p ESCAPE e),COUNT(DISTINCT id) FILTER(WHERE v LIKE p ESCAPE LEFT(e,0)) FROM t">("distinct_filters");
        compare.template operator()<"SELECT v LIKE p ESCAPE e,COUNT(*) FROM t GROUP BY v LIKE p ESCAPE e ORDER BY 1">("ordered_boolean_group");
        compare.template operator()<"SELECT a.id,b.id,a.v LIKE b.p ESCAPE b.e FROM t a LEFT JOIN t b ON a.id=b.id AND b.id<4 ORDER BY a.id">("ordered_outer_join");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-pattern-XXXXXX";CHECK(::mkdtemp(directory));
    auto const path=std::string(directory)+"/wal";
    {
        allocation_probe::scope allocations;
        using Params=Q<"SELECT id FROM t WHERE v LIKE $1 ESCAPE $2 ORDER BY id">;
        std::size_t seen{};
        CHECK(run<Params>(db,[&](auto row){++seen;CHECK(row.id==1);},{.p1="a!%b",.p2="!"}));CHECK(seen==1);
        CHECK(run<Params>(db,[](auto){CHECK(false);},{.p1="a%",.p2={}}));
        auto bad=run<Params>(db,[](auto){CHECK(false);},{.p1="a%",.p2="xx"});
        CHECK(!bad && bad.error()==ctdb::error::invalid_pattern);
        bad=run<Params>(db,[](auto){CHECK(false);},{.p1="a!",.p2="!"});
        CHECK(!bad && bad.error()==ctdb::error::invalid_pattern);
        bad=run<Params>(db,[](auto){CHECK(false);},{.p1="a%",.p2=std::string_view("\x80",1)});
        CHECK(!bad && bad.error()==ctdb::error::invalid_text_encoding);
        CHECK(run<Q<"SELECT CASE WHEN id=1 THEN v LIKE p ESCAPE e ELSE FALSE END FROM t">>(db,[](auto){}));
        CHECK(db.insert<"t">({7,"abc","a%","xx",false}));
        auto late=run<Q<"SELECT v LIKE p ESCAPE e FROM t">>(db,[](auto){CHECK(false);} );
        CHECK(!late && late.error()==ctdb::error::invalid_pattern);
        CHECK(run<Q<"SELECT CASE WHEN id=7 THEN FALSE ELSE v LIKE p ESCAPE e END FROM t">>(db,[](auto){}));
        ctdb::transactional_database<C,8192,16> wal;CHECK(wal.create(path));CHECK(wal.begin());seed(wal);
        CHECK(wal.insert<"t">({7,"abc","a%","xx",false}));CHECK(wal.commit());
        using Bad=S<"UPDATE t SET hit=v LIKE p ESCAPE e RETURNING hit">;Bad::workspace<16> bad_work;
        auto result=Bad{}.execute(wal,{},bad_work,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==ctdb::error::invalid_pattern);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.hit==false);}));
        using Good=S<"WITH changed AS (UPDATE t SET hit=v LIKE p ESCAPE e WHERE id<7 RETURNING id,hit) SELECT id FROM changed WHERE hit ORDER BY id">;
        Good::workspace<16> work;seen=0;
        CHECK(Good{}.execute(wal,{},work,[&](auto row){++seen;CHECK(row.id==1 || row.id==3);}));CHECK(seen==2);
        using Del=S<"DELETE FROM t WHERE id=7 RETURNING v !~~* 'z%' AS hit">;Del::workspace<16> del;
        CHECK(Del{}.execute(wal,{},del,[](auto row){CHECK(row.hit==true);}));
        using Insert=S<"INSERT INTO t(id,v,p,e) VALUES(8,'a%b','a!%b','!') RETURNING v LIKE p ESCAPE e AS hit">;
        Insert::workspace<16> insert;CHECK(Insert{}.execute(wal,{},insert,[](auto row){CHECK(row.hit==true);}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path));
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.hit==true);}));CHECK(wal.close());
    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(directory)==0);
}
