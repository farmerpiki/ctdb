#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"delete using line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",32>;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T,U>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
using Indexed=Q<"SELECT t.id FROM t,u WHERE t.n=u.id">;
static_assert(Indexed::uses_primary_key_join && !Indexed::needs_workspace);
static_assert(!Q<"SELECT t.id FROM t,u WHERE t.n=u.id OR t.id=1">::uses_primary_key_join);
static_assert(!Q<"SELECT t.id FROM t LEFT JOIN u ON TRUE WHERE t.n=u.id">::uses_primary_key_join);
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,10,"one"}));CHECK(db.template insert<"t">({2,20,"two"}));
    CHECK(db.template insert<"t">({3,{},"three"}));CHECK(db.template insert<"t">({4,40,"four"}));
    CHECK(db.template insert<"u">({10,10}));CHECK(db.template insert<"u">({11,10}));
    CHECK(db.template insert<"u">({20,20}));CHECK(db.template insert<"u">({21,{}}));
}
int main(int argc,char** argv) {
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        ctdb::database<C,16,16> db;seed(db);
        if(script)std::println("{}; {}; INSERT INTO t VALUES(1,10,'one'),(2,20,'two'),(3,NULL,'three'),(4,40,'four'); INSERT INTO u VALUES(10,10),(11,10),(20,20),(21,NULL);",T::sql_text,U::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {std::array<typename Q<SQL>::workspace_type,32> work;CHECK(Q<SQL>{}.execute(db.view(),{},[](auto row){std::println("{}",row.v);},work));}
        };
        compare.template operator()<"SELECT t.id AS v FROM t CROSS JOIN u">("cross");
        compare.template operator()<"SELECT t.id AS v FROM t,u">("comma");
        compare.template operator()<"SELECT t.id AS v FROM t,u WHERE t.n=u.id">("indexed");
        compare.template operator()<"SELECT t.id AS v FROM t CROSS JOIN u WHERE t.n=u.id AND u.n=10">("indexed_residual");
        compare.template operator()<"SELECT t.id AS v FROM t,u WHERE t.n=u.id OR t.id=1">("or");
        compare.template operator()<"SELECT COUNT(*) AS v FROM t CROSS JOIN u WHERE t.n=u.n">("duplicates");
        compare.template operator()<"SELECT t.id AS v FROM t,u WHERE t.n IS NOT DISTINCT FROM u.n">("nulls");
        compare.template operator()<"SELECT t.id AS v FROM t,u ORDER BY t.id,u.id LIMIT 3 OFFSET 2">("ordered_page");
        char directory[]="/dev/shm/ctdb-delete-differential-XXXXXX";CHECK(::mkdtemp(directory));
        std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
        auto mutation=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            ctdb::transactional_database<C,16384,16,16> wal;
            if(script)std::println("TRUNCATE t,u; INSERT INTO t VALUES(1,10,'one'),(2,20,'two'),(3,NULL,'three'),(4,40,'four'); INSERT INTO u VALUES(10,10),(11,10),(20,20),(21,NULL);");
            else {CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());}
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {typename S<SQL>::template workspace<16> work;CHECK(S<SQL>{}.execute(wal,{},work,[](auto row){std::println("{}",row.v);}));}
            std::println("{}CASE {}_target",script?"\\echo ":"",name);
            if(script)std::println("SELECT id FROM t;");
            else wal.get_table<"t">().for_each([](auto row){std::println("{}",row.id);});
            std::println("{}CASE {}_source",script?"\\echo ":"",name);
            if(script)std::println("SELECT id FROM u;");
            else {wal.get_table<"u">().for_each([](auto row){std::println("{}",row.id);});CHECK(wal.close());CHECK(::unlink(path.data())==0);}
        };
        mutation.template operator()<"DELETE FROM t AS target USING u source WHERE target.n=source.n RETURNING target.id AS v">("delete_duplicates");
        mutation.template operator()<"DELETE FROM t USING u WHERE t.n=u.id RETURNING t.id AS v">("delete_indexed");
        mutation.template operator()<"DELETE FROM t USING t other WHERE t.id<=other.id RETURNING t.id AS v">("delete_self");
        mutation.template operator()<"DELETE FROM t USING u RETURNING t.id AS v">("delete_all");
        mutation.template operator()<"DELETE FROM t USING u WHERE FALSE RETURNING t.id AS v">("delete_none");
        mutation.template operator()<"DELETE FROM t USING u WHERE t.n IS NOT DISTINCT FROM u.n RETURNING t.id AS v">("delete_nulls");
        mutation.template operator()<"WITH chosen AS(SELECT id FROM u), removed AS(DELETE FROM t USING chosen WHERE t.n=chosen.id RETURNING t.id,t.n) INSERT INTO u(id,n) SELECT id,n FROM removed RETURNING id AS v">("delete_cte");
        CHECK(::rmdir(directory)==0);
        return 0;
    }
    char directory[]="/dev/shm/ctdb-delete-using-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        ctdb::transactional_database<C,16384,16,16> db;CHECK(db.create(path.data()));CHECK(db.begin());seed(db);CHECK(db.commit());
        using Bad=S<"DELETE FROM t USING u WHERE t.n=u.n RETURNING 1/(t.id-2) AS v">;
        Bad::workspace<4> bad;auto failed=Bad{}.execute(db,{},bad,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
        CHECK(db.get_table<"t">().size()==4);
        using Delete=S<"DELETE FROM t AS target USING u AS source WHERE target.n=source.n RETURNING target.id,tag">;
        Delete::workspace<1> short_work;failed=Delete{}.execute(db,{},short_work,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::workspace_exhausted);CHECK(db.get_table<"t">().size()==4);
        // Three join matches, two distinct targets: capacity two is sufficient.
        Delete::workspace<2> work;std::size_t seen{};
        CHECK(Delete{}.execute(db,{},work,[&](auto row){CHECK(row.id<=2);CHECK(row.tag && (*row.tag=="one" || *row.tag=="two"));++seen;}));CHECK(seen==2);
        CHECK(db.get_table<"t">().size()==2 && db.get_table<"u">().size()==4);
        using Cte=S<"WITH chosen AS(SELECT id FROM t WHERE id=3), removed AS(DELETE FROM t USING chosen WHERE t.id=chosen.id RETURNING t.id,t.n) INSERT INTO u(id,n) SELECT id,n FROM removed RETURNING id">;
        Cte::workspace<4> cte;CHECK(Cte{}.execute(db,{},cte,[](auto row){CHECK(row.id==3);}));
        CHECK(db.get_table<"t">().size()==1 && db.get_table<"u">().size()==5);
        using Self=S<"DELETE FROM t USING t other WHERE t.id=other.id RETURNING t.id">;
        Self::workspace<1> self;CHECK(Self{}.execute(db,{},self,[](auto row){CHECK(row.id==4);}));
        using All=S<"DELETE FROM u USING t RETURNING u.id">;
        All::workspace<1> empty;CHECK(All{}.execute(db,{},empty,[](auto){CHECK(false);}));CHECK(db.get_table<"u">().size()==5);
        CHECK(db.begin());CHECK(db.insert<"t">({9,9,"nine"}));CHECK(db.commit());
        All::workspace<5> all;seen=0;CHECK(All{}.execute(db,{},all,[&](auto){++seen;}));CHECK(seen==5);
        CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));
        CHECK(db.get_table<"u">().size()==0 && db.get_table<"t">().size()==1);CHECK(db.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
