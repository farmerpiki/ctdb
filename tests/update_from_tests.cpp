#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"update from line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER DEFAULT 7,tag TEXT DEFAULT 'default')",32>;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",64>;
using C=ctdb::sql::catalog<T,U>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,10,"one"}));CHECK(db.template insert<"t">({2,20,"two"}));
    CHECK(db.template insert<"t">({3,{},"three"}));CHECK(db.template insert<"t">({4,40,"four"}));
    CHECK(db.template insert<"u">({10,10,"ten"}));CHECK(db.template insert<"u">({11,10,"ten"}));
    CHECK(db.template insert<"u">({20,20,"twenty"}));CHECK(db.template insert<"u">({21,{},"null"}));
}
using Parameter=S<"UPDATE t SET n=u.n+$1 FROM u WHERE t.n=u.id AND t.id=$2 RETURNING t.id">;
static_assert(std::same_as<decltype(Parameter::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Parameter::parameters::p2),std::optional<std::int32_t>>);
int main(int argc,char** argv) {
    char directory[]="/dev/shm/ctdb-update-from-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; {};",T::sql_text,U::sql_text);
        auto mutation=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            ctdb::transactional_database<C,16384,16,16> db;
            if(script)std::println("TRUNCATE t,u; INSERT INTO t VALUES(1,10,'one'),(2,20,'two'),(3,NULL,'three'),(4,40,'four'); INSERT INTO u VALUES(10,10,'ten'),(11,10,'ten'),(20,20,'twenty'),(21,NULL,'null');");
            else {CHECK(db.create(path.data()));CHECK(db.begin());seed(db);CHECK(db.commit());}
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {typename S<SQL>::template workspace<16> work;CHECK(S<SQL>{}.execute(db,{},work,[](auto row){std::println("{}",row.v);}));}
            auto const output=[](auto row) {
                std::print("{}|",row.id);if(row.n)std::print("{}",*row.n);
                std::println("|{}",row.tag.value_or(""));
            };
            std::println("{}CASE {}_target",script?"\\echo ":"",name);
            if(script)std::println("SELECT id,n,tag FROM t;");else db.get_table<"t">().for_each(output);
            std::println("{}CASE {}_source",script?"\\echo ":"",name);
            if(script)std::println("SELECT id,n,tag FROM u;");
            else {db.get_table<"u">().for_each(output);CHECK(db.close());CHECK(::unlink(path.data())==0);}
        };
        mutation.template operator()<"UPDATE t SET n=u.n,tag=u.tag FROM u WHERE t.n=u.id RETURNING t.id AS v">("indexed");
        mutation.template operator()<"UPDATE t AS target SET n=target.n+source.n,tag=COALESCE(source.tag,target.tag) FROM u source WHERE target.n=source.id RETURNING target.id AS v">("expressions");
        mutation.template operator()<"UPDATE t target SET n=COALESCE(other.n,0)+1 FROM t other WHERE target.id=other.id RETURNING target.id AS v">("self");
        mutation.template operator()<"UPDATE t SET n=t.n+1 FROM u WHERE t.n=u.n RETURNING t.id AS v">("duplicate_matches");
        mutation.template operator()<"UPDATE t SET n=u.n FROM u WHERE t.n IS NOT DISTINCT FROM u.n RETURNING t.id AS v">("nulls");
        mutation.template operator()<"UPDATE t SET n=7 FROM u RETURNING t.id AS v">("unfiltered");
        mutation.template operator()<"UPDATE t SET n=u.n FROM u WHERE FALSE RETURNING t.id AS v">("none");
        mutation.template operator()<"UPDATE t SET (n,tag)=ROW(DEFAULT,u.tag) FROM u WHERE t.n=u.id RETURNING t.id AS v">("row_defaults");
        mutation.template operator()<"UPDATE t SET (n,tag)=(t.n+1,'edited') WHERE id<=2 RETURNING id AS v">("grouped_plain");
        mutation.template operator()<"UPDATE t SET (n)=ROW(8) WHERE id=1 RETURNING id AS v">("single_row");
        mutation.template operator()<"WITH totals AS(SELECT n,SUM(n)::INTEGER AS total FROM u GROUP BY n) UPDATE t SET n=totals.total FROM totals WHERE t.n=totals.n RETURNING t.id AS v">("aggregate_cte");
        mutation.template operator()<"WITH changed AS(UPDATE t SET (n,tag)=(u.n+1,u.tag) FROM u WHERE t.n=u.id RETURNING t.id,t.n) INSERT INTO u(id,n,tag) SELECT id+100 AS id,n,'copy' AS tag FROM changed RETURNING id AS v">("modifying_cte");
        mutation.template operator()<"INSERT INTO t(id,n,tag) VALUES(1,99,'new') ON CONFLICT(id) DO UPDATE SET (n,tag)=(excluded.n,t.tag) RETURNING id AS v">("upsert_grouped");
        CHECK(::rmdir(directory)==0);return 0;
    }
    {
        allocation_probe::scope allocations;
        ctdb::transactional_database<C,16384,16,16> db;CHECK(db.create(path.data()));CHECK(db.begin());seed(db);CHECK(db.commit());
        using Bad=S<"UPDATE t SET n=1/(u.n-20) FROM u WHERE t.n=u.id RETURNING t.id">;
        Bad::workspace<4> bad;auto failed=Bad{}.execute(db,{},bad,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
        CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==10);}));
        using Returning=S<"UPDATE t SET n=u.n+1 FROM u WHERE t.n=u.id RETURNING 1/(t.id-2) AS v">;
        Returning::workspace<4> ret;failed=Returning{}.execute(db,{},ret,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
        CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==10);}));
        using IgnoredError=S<"UPDATE t SET n=1/(u.id-11) FROM u WHERE t.n=u.n RETURNING t.id">;
        IgnoredError::workspace<4> ignored;
        failed=IgnoredError{}.execute(db,{},ignored,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
        CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==10);}));
        CHECK(db.begin());CHECK(db.replace<"u">(11,{11,10,"0123456789012345678901234567890123456789"}));CHECK(db.commit());
        using IgnoredText=S<"UPDATE t SET tag=u.tag FROM u WHERE t.n=u.n RETURNING t.tag">;
        IgnoredText::workspace<4> ignored_text;
        failed=IgnoredText{}.execute(db,{},ignored_text,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::text_too_long);
        CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.tag=="one");}));
        CHECK(db.begin());CHECK(db.replace<"u">(11,{11,10,"ten"}));CHECK(db.commit());
        using Duplicate=S<"UPDATE t SET n=t.n+1 FROM u WHERE t.n=u.n RETURNING t.*">;
        Duplicate::workspace<1> short_work;failed=Duplicate{}.execute(db,{},short_work,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::workspace_exhausted);
        Duplicate::workspace<2> duplicate;std::size_t seen{};
        CHECK(Duplicate{}.execute(db,{},duplicate,[&](auto row){CHECK(row.n==11 || row.n==21);++seen;}));CHECK(seen==2);
        CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==11);}));
        Parameter::workspace<2> parameter;seen=0;CHECK(Parameter{}.execute(db,{.p1=5,.p2=1},parameter,[&](auto row){CHECK(row.id==1);++seen;}));CHECK(seen==1);
        CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==15);}));
        using Defaults=S<"UPDATE t SET (n,tag)=ROW(DEFAULT,DEFAULT) WHERE id=4 RETURNING *">;
        Defaults::workspace<1> defaults;CHECK(Defaults{}.execute(db,{},defaults,[](auto row){CHECK(row.n==7 && row.tag=="default");}));
        using Cte=S<"WITH chosen AS(SELECT id,n,tag FROM u WHERE id=20), changed AS(UPDATE t SET (n,tag)=(chosen.n,chosen.tag) FROM chosen WHERE t.id=2 RETURNING t.id,t.n,t.tag) INSERT INTO u(id,n,tag) SELECT id,n,tag FROM changed RETURNING tag">;
        Cte::workspace<4> cte;CHECK(Cte{}.execute(db,{},cte,[](auto row){CHECK(row.tag=="twenty");}));
        CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));
        CHECK(db.get_table<"t">().with_key(2,[](auto row){CHECK(row.n==20 && row.tag=="twenty");}));CHECK(db.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);
    {
        using Sequenced=ctdb::sql::create_table<"CREATE TABLE sequenced(id INTEGER PRIMARY KEY,n SERIAL)">;
        using Schema=ctdb::sql::catalog<Sequenced,U>;
        ctdb::transactional_database<Schema,16384,4,4> db;CHECK(db.create(path.data()));CHECK(db.begin());
        CHECK(db.insert<"sequenced">({1,99}));CHECK(db.insert<"u">({1,1,"a"}));CHECK(db.insert<"u">({2,1,"b"}));CHECK(db.commit());
        using Default=ctdb::sql::statement<"UPDATE sequenced SET n=DEFAULT FROM u WHERE sequenced.id=u.n RETURNING sequenced.n",Schema>;
        Default::workspace<1> work;CHECK(Default{}.execute(db,{},work,[](auto row){CHECK(row.n==1);}));
        CHECK(db.nextval<"sequenced","n">()==3);CHECK(db.close());
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
