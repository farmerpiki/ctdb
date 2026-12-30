#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"source returning line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",32>;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT,bonus INTEGER)",64>;
using C=ctdb::sql::catalog<T,U>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
using OnlyTarget=S<"DELETE FROM t USING u WHERE t.n=u.id RETURNING t.*">::pipeline::part;
using WithSource=S<"DELETE FROM t USING u WHERE t.n=u.id RETURNING u.*">::pipeline::part;
static_assert(!OnlyTarget::source_returning && OnlyTarget::source::query_type::plan.visible_count==3);
static_assert(WithSource::source_returning && WithSource::source::query_type::plan.visible_count==7);
static_assert(ctdb::detail::text_capacity(^^WithSource::result_type::tag)==64);
template<class DB>void seed(DB& db) {
    CHECK(db.template insert<"t">({1,10,"one"}));CHECK(db.template insert<"t">({2,20,"two"}));
    CHECK(db.template insert<"t">({3,{},"three"}));CHECK(db.template insert<"t">({4,40,"four"}));
    CHECK(db.template insert<"u">({10,10,"ten",1}));CHECK(db.template insert<"u">({11,10,"ten",1}));
    CHECK(db.template insert<"u">({20,20,"twenty",2}));CHECK(db.template insert<"u">({21,{},"null",{}}));
}
int main(int argc,char** argv) {
    char directory[]="/dev/shm/ctdb-source-returning-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    if(script)std::println("{}; {};",T::sql_text,U::sql_text);
    {
        allocation_probe::scope allocations;
        auto emit=[&](auto const& row) {
            if(argc!=2)return;
            bool first=true;
            template for(constexpr auto member:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
                if(!first)std::print("|");
                first=false;
                auto const scalar=[](auto const& value) {
                    if constexpr(std::same_as<std::remove_cvref_t<decltype(value)>,bool>)std::print("{}",value?"t":"f");
                    else std::print("{}",value);
                };
                auto const& value=row.[:member:];
                if constexpr(ctdb::detail::nullable_type(std::meta::type_of(member))) {if(value)scalar(*value);}
                else scalar(value);
            }
            std::println("");
        };
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            ctdb::transactional_database<C,16384,16,16> db;
            if(script)std::println("TRUNCATE t,u; INSERT INTO t VALUES(1,10,'one'),(2,20,'two'),(3,NULL,'three'),(4,40,'four'); INSERT INTO u VALUES(10,10,'ten',1),(11,10,'ten',1),(20,20,'twenty',2),(21,NULL,'null',NULL);");
            else {CHECK(db.create(path.data()));CHECK(db.begin());seed(db);CHECK(db.commit());}
            if(argc==2)std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {typename S<SQL>::template workspace<16> work;CHECK(S<SQL>{}.execute(db,{},work,[&](auto const& row){CHECK(!db.in_transaction());emit(row);}));}
            if(argc==2)std::println("{}CASE {}_target",script?"\\echo ":"",name);
            if(script)std::println("TABLE t;");else db.get_table<"t">().for_each(emit);
            if(argc==2)std::println("{}CASE {}_source",script?"\\echo ":"",name);
            if(script)std::println("TABLE u;");else {db.get_table<"u">().for_each(emit);CHECK(db.close());CHECK(::unlink(path.data())==0);}
        };
        compare.template operator()<"UPDATE t SET n=u.n FROM u WHERE t.n=u.id RETURNING u.id,u.n,u.tag,bonus">("update_source");
        compare.template operator()<"UPDATE t SET n=u.n+1 FROM u WHERE t.n=u.id RETURNING t.id,t.n,u.n">("update_target_source");
        compare.template operator()<"UPDATE t SET n=u.n+1 FROM u WHERE t.n=u.id RETURNING *">("update_star");
        compare.template operator()<"UPDATE t SET n=u.n+1 FROM u WHERE t.n=u.id RETURNING u.*,t.*">("update_stars");
        compare.template operator()<"UPDATE t target SET n=source.n+1 FROM u source WHERE target.n=source.id RETURNING target.*,source.*">("update_aliases");
        compare.template operator()<"UPDATE t SET n=u.n FROM u WHERE t.n=u.id RETURNING t.n+u.n,COALESCE(u.tag,t.tag),u.n ISNULL">("update_expression");
        compare.template operator()<"UPDATE t SET n=u.n FROM u WHERE t.n IS NOT DISTINCT FROM u.n RETURNING t.id,CASE WHEN u.n ISNULL THEN 0 ELSE u.n END">("update_case");
        compare.template operator()<"UPDATE t SET n=u.n FROM u WHERE FALSE RETURNING *">("update_no_match");
        compare.template operator()<"UPDATE t SET n=t.n+1 FROM u WHERE t.n=u.n RETURNING t.id,t.n,u.n,u.tag">("update_duplicates");
        compare.template operator()<"UPDATE t SET n=t.n+1,tag='edited' FROM t source WHERE t.id=source.id RETURNING t.id,t.n,source.n,t.tag,source.tag">("update_self");
        compare.template operator()<"DELETE FROM t USING u WHERE t.n=u.id RETURNING u.id,u.n,u.tag,bonus">("delete_source");
        compare.template operator()<"DELETE FROM t USING u WHERE t.n=u.id RETURNING *">("delete_star");
        compare.template operator()<"DELETE FROM t USING u WHERE t.n=u.id RETURNING u.*,t.*">("delete_stars");
        compare.template operator()<"DELETE FROM t target USING u source WHERE target.n=source.id RETURNING target.*,source.*">("delete_aliases");
        compare.template operator()<"DELETE FROM t USING u WHERE t.n=u.id RETURNING t.n+u.n,COALESCE(u.tag,t.tag),u.n ISNULL">("delete_expression");
        compare.template operator()<"DELETE FROM t USING u WHERE t.n IS NOT DISTINCT FROM u.n RETURNING t.id,u.n,u.tag">("delete_nulls");
        compare.template operator()<"DELETE FROM t USING u WHERE FALSE RETURNING *">("delete_no_match");
        compare.template operator()<"DELETE FROM t USING u WHERE t.n=u.n RETURNING t.id,u.n,u.tag">("delete_duplicates");
        compare.template operator()<"DELETE FROM t USING t source WHERE t.id=source.id RETURNING t.*,source.*">("delete_self");
        compare.template operator()<"WITH c(k,v) AS(VALUES(1,9),(2,8)) UPDATE t SET n=c.v FROM c WHERE t.id=c.k RETURNING t.id,c.*">("readonly_cte");
        compare.template operator()<"WITH c(k,v) AS(SELECT n,SUM(n) FROM u GROUP BY n) DELETE FROM t USING c WHERE t.n=c.k RETURNING t.id,c.*">("aggregate_cte");
        compare.template operator()<"WITH changed AS(UPDATE t SET n=u.n+1 FROM u WHERE t.n=u.id RETURNING t.id,u.tag) INSERT INTO u(id,n,tag) SELECT id+100,id,tag FROM changed RETURNING *">("update_cte");
        compare.template operator()<"WITH gone AS(DELETE FROM t USING u WHERE t.n=u.id RETURNING t.id,u.tag) INSERT INTO u(id,n,tag) SELECT id+100,id,tag FROM gone RETURNING *">("delete_cte");
        compare.template operator()<"UPDATE t SET n=u.n FROM u WHERE t.n=u.id RETURNING ROW(t.n,u.n) IS NOT NULL,COALESCE(u.n>10,FALSE)">("returned_predicate");
        compare.template operator()<"DELETE FROM t USING u WHERE t.n=u.id RETURNING u.*">("source_only_star");
        if(argc!=2) {
            ctdb::transactional_database<C,16384,16,16> db;CHECK(db.create(path.data()));CHECK(db.begin());seed(db);CHECK(db.commit());
            using BadUpdate=S<"UPDATE t SET n=u.n+1 FROM u WHERE t.n=u.id RETURNING 1/(u.id-20)">;
            BadUpdate::workspace<4> bad_update;
            auto failed=BadUpdate{}.execute(db,{},bad_update,[](auto){CHECK(false);});
            CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
            using BadDelete=S<"DELETE FROM t USING u WHERE t.n=u.id RETURNING 1/(u.id-20)">;
            BadDelete::workspace<4> bad_delete;
            failed=BadDelete{}.execute(db,{},bad_delete,[](auto){CHECK(false);});
            CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);CHECK(db.get_table<"t">().size()==4);
            using Short=S<"DELETE FROM t USING u WHERE t.n=u.id RETURNING u.*">;
            Short::workspace<1> short_work;
            failed=Short{}.execute(db,{},short_work,[](auto){CHECK(false);});
            CHECK(!failed && failed.error().record==ctdb::error::workspace_exhausted);CHECK(db.get_table<"t">().size()==4);
            using Snapshot=S<"UPDATE t SET n=t.n+1,tag='updated' FROM t source WHERE t.id=1 AND source.id=t.id RETURNING t.tag,source.tag,t.n,source.n">;
            Snapshot::workspace<1> snapshot;
            CHECK(Snapshot{}.execute(db,{},snapshot,[&](auto row){CHECK(!db.in_transaction());CHECK(row.tag=="updated" && row.r_tag=="one" && row.n==11 && row.r_n==10);}));
            using Duplicate=S<"UPDATE t SET n=t.n+1 FROM u WHERE t.id=1 AND u.n=10 RETURNING 1/(u.id-11)">;
            Duplicate::workspace<1> duplicate;std::size_t seen{};
            CHECK(Duplicate{}.execute(db,{},duplicate,[&](auto row){++seen;CHECK(row.r_column==-1);}));CHECK(seen==1);
            using IgnoredError=S<"UPDATE t SET n=1/(u.id-11) FROM u WHERE t.id=1 AND u.n=10 RETURNING u.tag">;
            IgnoredError::workspace<1> ignored_error;
            failed=IgnoredError{}.execute(db,{},ignored_error,[](auto){CHECK(false);});
            CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
            CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==12);}));
            using Params=S<"UPDATE t SET n=t.n+$1 FROM u WHERE t.id=1 AND u.id=10 RETURNING u.n+$2">;
            Params::workspace<1> params;
            CHECK(Params{}.execute(db,{.p1=0,.p2=7},params,[](auto row){CHECK(row.r_column==17);}));
            static constexpr std::string_view long_text="012345678901234567890123456789012345678901234567890123456789";
            CHECK(db.begin());CHECK(db.replace<"u">(10,{10,10,long_text,1}));CHECK(db.commit());
            using Lifetime=S<"WITH changed AS(UPDATE t SET n=t.n+1 FROM u WHERE t.id=1 AND u.id=10 RETURNING t.id,u.tag), gone AS(DELETE FROM u WHERE id=10 RETURNING id) INSERT INTO u(id,n,tag) SELECT 99,id,tag FROM changed RETURNING tag">;
            Lifetime::workspace<4> lifetime;
            CHECK(Lifetime{}.execute(db,{},lifetime,[](auto row){CHECK(row.tag==long_text);}));
            using SelfDelete=S<"DELETE FROM t USING t source WHERE t.id=2 AND source.id=t.id RETURNING t.tag,source.tag">;
            SelfDelete::workspace<1> self_delete;
            CHECK(SelfDelete{}.execute(db,{},self_delete,[](auto row){CHECK(row.tag=="two" && row.r_tag=="two");}));
            CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));
            CHECK(db.get_table<"u">().with_key(99,[](auto row){CHECK(row.tag==long_text);}));
            CHECK(db.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==13 && row.tag=="updated");}));
            CHECK(!db.get_table<"t">().contains(2));CHECK(db.close());CHECK(::unlink(path.data())==0);
            CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
    }
    CHECK(::rmdir(directory)==0);
}
