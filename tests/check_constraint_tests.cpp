#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "storage_fixture.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"check line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<R"SQL(CREATE TABLE t(
    id INTEGER PRIMARY KEY,
    quantity INTEGER CONSTRAINT positive CHECK(quantity>0),
    maximum INTEGER,
    label VARCHAR(4),
    marker CHAR(3),
    CONSTRAINT ordered CHECK(quantity<=maximum) ENFORCED,
    CHECK(label NOT LIKE 'x%' ESCAPE LEFT('!z',1)),
    CHECK(length(label)<=4 AND octet_length(marker)=3),
    CHECK(NULL),CHECK(TRUE),
    CONSTRAINT inactive CHECK(quantity<0) NOT ENFORCED
))SQL",32>;
using C=ctdb::sql::catalog<T>;
using Changed=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,quantity INTEGER CHECK(quantity>=0),maximum INTEGER,label VARCHAR(4),marker CHAR(3))",32>;
static_assert(ctdb::detail::disk::schema_id<C>()!=ctdb::detail::disk::schema_id<ctdb::sql::catalog<Changed>>());
using NoCheck=ctdb::sql::create_table<"CREATE TABLE plain(id INTEGER PRIMARY KEY,n INTEGER)">;
using Dormant=ctdb::sql::create_table<"CREATE TABLE dormant(id INTEGER PRIMARY KEY,n INTEGER CHECK(n>0) NOT ENFORCED)">;
static_assert(!ctdb::sql::catalog<NoCheck>::has_checks<0>);
static_assert(ctdb::sql::catalog<Dormant>::has_checks<0> && !ctdb::sql::catalog<Dormant>::has_enforced_checks<0>);
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
void test_rows(auto& db) {
    CHECK(db.template insert<"t">({1,2,5,"abcd   ","a"}));
    CHECK(db.template insert<"t">({2,{},{},{},{}}));
    CHECK(db.template insert<"t">({3,3,5,"é🙂","b"}));
    auto bad=db.template insert<"t">({4,0,5,"abc","a"});CHECK(!bad && bad.error()==ctdb::error::check_violation);
    bad=db.template insert<"t">({4,6,5,"abc","a"});CHECK(!bad && bad.error()==ctdb::error::check_violation);
    bad=db.template insert<"t">({4,2,5,"xyz","a"});CHECK(!bad && bad.error()==ctdb::error::check_violation);
    bad=db.template replace<"t">(1,{1,-1,5,"abc","a"});CHECK(!bad && bad.error()==ctdb::error::check_violation);
    CHECK(db.template get_table<"t">().with_key(1,[](auto row){CHECK(row.quantity==2 && row.label=="abcd" && row.marker->raw()=="a  ");}));
}
template<ctdb::sql::fixed_string SQL,bool Failure=false> void compare(auto& db,bool script,char const* label) {
    std::println("{}CASE {}",script?"\\echo ":"",label);
    if(script) {
        if constexpr(Failure)std::println("DO $test$ BEGIN BEGIN {}; RAISE EXCEPTION 'expected failure'; EXCEPTION WHEN check_violation THEN NULL; END; END $test$; SELECT '23514';",SQL.view());
        else std::println("{};",SQL.view());
    } else {
        using Query=S<SQL>;typename Query::template workspace<16> work;
        auto const result=Query{}.execute(db,{},work,[&](auto const& row) {
            if constexpr(Failure)CHECK(false);
            else {std::print("{}|",row.id);if(row.quantity)std::print("{}",*row.quantity);std::println("");}
        });
        if constexpr(Failure) {CHECK(!result && result.error().record==ctdb::error::check_violation);std::println("23514");}
        else CHECK(result);
    }
}
int main(int argc,char** argv) {

    char directory[]="/dev/shm/ctdb-check-XXXXXX";CHECK(::mkdtemp(directory));
    auto const wal_path=std::string(directory)+"/wal",snapshot_path=std::string(directory)+"/snapshot";
    auto const corrupt_path=std::string(directory)+"/corrupt",baseline_path=std::string(directory)+"/baseline";
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        ctdb::transactional_database<C,8192,16> db;
        if(script)std::println("{}; INSERT INTO t VALUES(1,2,5,'abcd   ','a'),(2,NULL,NULL,NULL,NULL),(3,3,5,'é🙂','b');",T::sql_text);
        else {CHECK(db.create(wal_path));CHECK(db.begin());test_rows(db);CHECK(db.commit());}
        compare<"UPDATE t SET quantity=quantity+3 WHERE id<>2 RETURNING id,quantity",true>(db,script,"late_error");
        compare<"SELECT id,quantity FROM t ORDER BY id",false>(db,script,"ordered_after_error");
        compare<"WITH changed AS (UPDATE t SET quantity=quantity+1 WHERE id<>2 RETURNING id,quantity) SELECT id,quantity FROM changed",false>(db,script,"cte");
        compare<"INSERT INTO t(id,quantity) VALUES(4,NULL) RETURNING id,quantity",false>(db,script,"null_insert");
        compare<"INSERT INTO t(id,quantity,maximum,label) VALUES(5,1,2,'xyz') RETURNING id,quantity",true>(db,script,"text_error");
        compare<"INSERT INTO t(id,quantity,maximum,label,marker) VALUES(1,-1,5,'ok','a') ON CONFLICT(id) DO NOTHING RETURNING id,quantity",true>(db,script,"conflict_skipped");
        compare<"INSERT INTO t(id,quantity,maximum,label,marker) VALUES(1,-1,5,'ok','a') ON CONFLICT(id) DO UPDATE SET quantity=1 RETURNING id,quantity",true>(db,script,"conflict_candidate");
        compare<"INSERT INTO t(id,quantity,maximum,label,marker) VALUES(1,1,5,'ok','a') ON CONFLICT(id) DO UPDATE SET quantity=-1 RETURNING id,quantity",true>(db,script,"conflict_update");
        compare<"INSERT INTO t VALUES(6,2,5,'abcd   ','a') RETURNING id,quantity",false>(db,script,"normalization");
        compare<"SELECT id,quantity FROM t ORDER BY id",false>(db,script,"ordered_final");
        if(!script){CHECK(db.close());CHECK(::unlink(wal_path.c_str())==0);}
        CHECK(::rmdir(directory)==0);return 0;
    }
    {
        allocation_probe::scope allocations;
        ctdb::database<C,16> memory;test_rows(memory);
        ctdb::persistent_database<C,16> snapshot,restored;test_rows(snapshot);
        CHECK(snapshot.checkpoint(snapshot_path));CHECK(restored.restore(snapshot_path));
        CHECK(restored.get_table<"t">().size()==3);
        ctdb::persistent_database<ctdb::sql::catalog<Changed>,16> changed;
        auto mismatch=changed.restore(snapshot_path);CHECK(!mismatch && mismatch.error()==ctdb::storage_error::schema_mismatch);
        ctdb::transactional_database<C,8192,16> wal;CHECK(wal.create(wal_path));CHECK(wal.begin());test_rows(wal);CHECK(wal.commit());
        using Bad=S<"UPDATE t SET quantity=quantity+3 WHERE id<>2 RETURNING id">;
        Bad::workspace<16> bad_work;auto failed=Bad{}.execute(wal,{},bad_work,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::check_violation);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.quantity==2);}));
        using Good=S<"WITH changed AS (UPDATE t SET quantity=quantity+1 WHERE id<>2 RETURNING id,quantity) SELECT SUM(quantity) AS total FROM changed">;
        Good::workspace<16> good;CHECK(Good{}.execute(wal,{},good,[](auto row){CHECK(row.total==7);}));
        using BadInsert=S<"INSERT INTO t(id,quantity,maximum) VALUES(5,1,2),(6,-1,2) RETURNING id">;
        BadInsert::workspace<16> insert;failed=BadInsert{}.execute(wal,{},insert,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::check_violation && !wal.get_table<"t">().contains(5));
        using Upsert=S<"INSERT INTO t(id,quantity,maximum) VALUES(1,1,5) ON CONFLICT(id) DO UPDATE SET quantity=-1 RETURNING id">;
        Upsert::workspace<16> upsert;failed=Upsert{}.execute(wal,{},upsert,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::check_violation);
        using Skipped=S<"INSERT INTO t(id,quantity,maximum) VALUES(1,-1,5) ON CONFLICT(id) DO NOTHING RETURNING id">;
        Skipped::workspace<16> skipped;failed=Skipped{}.execute(wal,{},skipped,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::check_violation);
        using Candidate=S<"INSERT INTO t(id,quantity,maximum) VALUES(1,-1,5) ON CONFLICT(id) DO UPDATE SET quantity=1 RETURNING id">;
        Candidate::workspace<16> candidate;failed=Candidate{}.execute(wal,{},candidate,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::check_violation);
        CHECK(wal.close());CHECK(wal.open(wal_path));CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(wal_path));
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.quantity==3);}));CHECK(wal.close());
        using Error=ctdb::sql::create_table<"CREATE TABLE arithmetic(id INTEGER PRIMARY KEY,n INTEGER CHECK(10/n>0))">;
        ctdb::database<ctdb::sql::catalog<Error>,4> errors;
        auto invalid=errors.insert<"arithmetic">({1,0});CHECK(!invalid && invalid.error()==ctdb::error::division_by_zero);
        using Lazy=ctdb::sql::create_table<"CREATE TABLE lazy(id INTEGER PRIMARY KEY,n INTEGER CHECK(CASE WHEN n=0 THEN TRUE ELSE 10/n>0 END))">;
        ctdb::database<ctdb::sql::catalog<Lazy>,4> lazy;CHECK(lazy.insert<"lazy">({1,0}));
        using Integrity=ctdb::sql::create_table<"CREATE TABLE integrity(id INTEGER PRIMARY KEY,n INTEGER NOT NULL CHECK(n>0))">;
        using IC=ctdb::sql::catalog<Integrity>;
        ctdb::persistent_database<IC,4> original,recovered;CHECK(original.insert<"integrity">({1,2}));CHECK(original.checkpoint(corrupt_path));
        CHECK(recovered.insert<"integrity">({2,3}));
        CHECK(storage_fixture::overwrite_last_i32(corrupt_path.c_str(),-1,8));
        auto corrupt=recovered.restore(corrupt_path);CHECK(!corrupt && corrupt.error()==ctdb::storage_error::constraint_violation);
        CHECK(recovered.get_table<"integrity">().size()==1 && recovered.get_table<"integrity">().contains(2));
        ctdb::transactional_database<IC,1024,4> base;CHECK(base.create(baseline_path));CHECK(base.begin());CHECK(base.insert<"integrity">({1,2}));CHECK(base.commit());CHECK(base.compact());CHECK(base.close());
        CHECK(storage_fixture::overwrite_last_i32(baseline_path.c_str(),-1,16));
        corrupt=base.open(baseline_path);CHECK(!corrupt && corrupt.error()==ctdb::storage_error::constraint_violation);
    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    for(auto const& path:{wal_path,snapshot_path,corrupt_path,baseline_path})CHECK(::unlink(path.c_str())==0);
    CHECK(::rmdir(directory)==0);
}
