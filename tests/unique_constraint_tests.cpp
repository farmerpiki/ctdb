#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "storage_fixture.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"unique line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using Forward=ctdb::sql::create_table<R"(CREATE TABLE forward_key(
    UNIQUE("select",a),id INTEGER PRIMARY KEY,a INTEGER,"select" INTEGER UNIQUE))">;
static_assert(Forward::definition.uniques[0].columns[0]==2 && Forward::definition.uniques[0].columns[1]==1);
static_assert(Forward::definition.uniques[1].columns[0]==2);
using T=ctdb::sql::create_table<R"(CREATE TABLE t(id INTEGER PRIMARY KEY,
    email VARCHAR(8) CONSTRAINT email_key UNIQUE, region INTEGER, tag CHAR(3),
    CONSTRAINT region_tag UNIQUE NULLS NOT DISTINCT(region,tag)))",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
void test_rows(auto& db) {
    CHECK(db.template insert<"t">({1,"a",1,"x"}));
    auto bad=db.template insert<"t">({2,"a",2,"y"});CHECK(!bad && bad.error()==ctdb::error::duplicate_key);
    bad=db.template insert<"t">({2,"b",1,"x "});CHECK(!bad && bad.error()==ctdb::error::duplicate_key);
    CHECK(db.template insert<"t">({2,{},2,"y"}));
    CHECK(db.template insert<"t">({3,{},{},{}}));
    bad=db.template insert<"t">({4,"c",{},{}});CHECK(!bad && bad.error()==ctdb::error::duplicate_key);
    bad=db.template replace<"t">(2,{2,"a",3,"z"});CHECK(!bad && bad.error()==ctdb::error::duplicate_key);
    CHECK(db.template get_table<"t">().with_key(2,[](auto row){CHECK(!row.email && row.region==2 && row.tag=="y");}));
    CHECK(db.template replace<"t">(1,{1,"b",3,"z"}));
    CHECK(db.template insert<"t">({4,"a",1,"x"}));
    CHECK(db.template erase<"t">(4));
    CHECK(db.template insert<"t">({4,"a",1,"x"}));
}
template<ctdb::sql::fixed_string SQL,bool Bad=false> void execute(auto& db) {
    using Q=S<SQL>;typename Q::template workspace<16> work;
    auto result=Q{}.execute(db,{},work,[](auto){});
    if constexpr(Bad)CHECK(!result && result.error().record==ctdb::error::duplicate_key);
    else CHECK(result);
}
template<ctdb::sql::fixed_string SQL,ctdb::error Expected=ctdb::error::capacity>
void compare(auto& db,bool script,char const* label) {
    constexpr bool failure=Expected!=ctdb::error::capacity;
    constexpr auto state=Expected==ctdb::error::cardinality_violation?"21000":"23505";
    std::println("{}CASE {}",script?"\\echo ":"",label);
    if(script) {
        if constexpr(failure)std::println("DO $test$ BEGIN BEGIN {}; RAISE EXCEPTION 'expected failure'; EXCEPTION WHEN SQLSTATE '{}' THEN NULL; END; END $test$; SELECT '{}';",SQL.view(),state,state);
        else std::println("{};",SQL.view());
    } else {
        using Q=S<SQL>;typename Q::template workspace<16> work;
        auto result=Q{}.execute(db,{},work,[](auto const& row) {
            CHECK(!failure);
            bool first=true;
            template for(constexpr auto field:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
                if(!first)std::print("|");
                first=false;
                auto const& value=row.[:field:];
                if(ctdb::detail::present(value)) {
                    auto const& scalar=ctdb::detail::unbox(value);
                    if constexpr(std::convertible_to<decltype(scalar),std::string_view>)std::print("{}",ctdb::detail::raw_text(scalar));
                    else std::print("{}",scalar);
                }
            }
            std::println("");
        });
        if constexpr(failure) {CHECK(!result && result.error().record==Expected);std::println("{}",state);}
        else CHECK(result);
    }
}
void oracle(auto& db,bool script) {
    if(script)std::println("{}; INSERT INTO t VALUES(1,'a',1,'x'),(2,NULL,2,'y'),(3,NULL,NULL,NULL);",T::sql_text);
    else {CHECK(db.begin());CHECK(db.template insert<"t">({1,"a",1,"x"}));CHECK(db.template insert<"t">({2,{},2,"y"}));CHECK(db.template insert<"t">({3,{},{},{}}));CHECK(db.commit());}
    compare<"INSERT INTO t VALUES(4,'a',3,'z') RETURNING id",ctdb::error::duplicate_key>(db,script,"duplicate");
    compare<"INSERT INTO t VALUES(4,'b',1,'x ') RETURNING id",ctdb::error::duplicate_key>(db,script,"char_padding");
    compare<"INSERT INTO t VALUES(4,'b',NULL,NULL) RETURNING id",ctdb::error::duplicate_key>(db,script,"null_composite");
    compare<"INSERT INTO t VALUES(4,'b',NULL,'x') RETURNING id">(db,script,"partial_null");
    compare<"INSERT INTO t VALUES(5,'e',NULL,'x') RETURNING id",ctdb::error::duplicate_key>(db,script,"partial_null_duplicate");
    compare<"INSERT INTO t VALUES(5,'b',9,'z') ON CONFLICT(email) DO UPDATE SET region=excluded.region,tag=excluded.tag RETURNING id,email,region,tag">(db,script,"unique_update");
    compare<"INSERT INTO t VALUES(5,'c',9,'z') ON CONFLICT(tag,region) DO UPDATE SET email=excluded.email RETURNING id,email,region,tag">(db,script,"composite_update");
    compare<"INSERT INTO t VALUES(5,'c',8,'s') ON CONFLICT DO NOTHING RETURNING id">(db,script,"all_arbiters");
    compare<"INSERT INTO t VALUES(5,'c',8,'s') ON CONFLICT(id) DO NOTHING RETURNING id",ctdb::error::duplicate_key>(db,script,"wrong_arbiter");
    compare<"INSERT INTO t VALUES(5,'c',8,'s'),(6,'c',7,'r') ON CONFLICT(email) DO UPDATE SET region=excluded.region RETURNING id",ctdb::error::cardinality_violation>(db,script,"repeat_update");
    compare<"UPDATE t SET email='same' WHERE id<>3 RETURNING id",ctdb::error::duplicate_key>(db,script,"late_failure");
    compare<"WITH changed AS (UPDATE t SET email='d' WHERE id=4 RETURNING id,email) SELECT id,email FROM changed">(db,script,"cte");
    compare<"INSERT INTO t VALUES(5,'abcdefgh ',6,'n') RETURNING id,email,region,tag">(db,script,"varchar_normalization");
    compare<"INSERT INTO t VALUES(6,'abcdefgh',7,'m') RETURNING id",ctdb::error::duplicate_key>(db,script,"varchar_duplicate");
    compare<"SELECT id,email,region,tag FROM t ORDER BY id">(db,script,"ordered_state");
}
void collisions() {
    using U=ctdb::sql::create_table<"CREATE TABLE collision(id INTEGER PRIMARY KEY,n INTEGER UNIQUE NULLS DISTINCT)">;
    ctdb::database<ctdb::sql::catalog<U>,8> db;
    for(int i=0;i<8;++i)CHECK(db.insert<"collision">({i,i*17}));
    CHECK(db.erase<"collision">(3));
    auto failed=db.insert<"collision">({8,7*17});CHECK(!failed && failed.error()==ctdb::error::duplicate_key);
    CHECK(db.insert<"collision">({8,8*17}));
    for(int i=0;i<1000;++i) {
        CHECK(db.replace<"collision">(8,{8,(i+8)*17}));
        failed=db.replace<"collision">(8,{8,7*17});CHECK(!failed && failed.error()==ctdb::error::duplicate_key);
    }
    CHECK(db.replace<"collision">(8,{8,{}}));CHECK(db.replace<"collision">(7,{7,{}}));
    using Pair=ctdb::sql::create_table<"CREATE TABLE pairs(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER,UNIQUE(a,b))">;
    ctdb::database<ctdb::sql::catalog<Pair>,8> pairs;
    CHECK(pairs.insert<"pairs">({1,{},1}));CHECK(pairs.insert<"pairs">({2,{},1}));
    CHECK(pairs.insert<"pairs">({3,1,{}}));CHECK(pairs.insert<"pairs">({4,1,{}}));
    CHECK(pairs.insert<"pairs">({5,1,1}));
    failed=pairs.insert<"pairs">({6,1,1});CHECK(!failed && failed.error()==ctdb::error::duplicate_key);
    using Changed=ctdb::sql::create_table<"CREATE TABLE pairs(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER,UNIQUE NULLS NOT DISTINCT(a,b))">;
    static_assert(ctdb::detail::disk::schema_id<ctdb::sql::catalog<Pair>>() != ctdb::detail::disk::schema_id<ctdb::sql::catalog<Changed>>());
}
void replacement_indexes() {
    ctdb::database<C,16> db;test_rows(db);
    auto const& table=db.get_table<"t">();
    // Only assignment-normalized key values decide which indexes need repair.
    for(int i=0;i<32;++i)CHECK(db.replace<"t">(1,{1,"b",3,"z  "}));
    CHECK(db.replace<"t">(2,{2,{},9,"q"}));
    CHECK(db.replace<"t">(2,{2,"new",9,"q"}));
    CHECK(table.with_unique<^^T::row_type::email>({0,"new",{},{}},[](auto row){CHECK(row.id==2);}));
    CHECK(db.replace<"t">(2,{2,{},9,"q"}));
    CHECK(!table.with_unique<^^T::row_type::email>({0,"new",{},{}},[](auto){CHECK(false);}));
    for(int i=0;i<32;++i)CHECK(db.replace<"t">(3,{3,{},{},{}}));
    auto duplicate=db.insert<"t">({5,{},{},{}});
    CHECK(!duplicate && duplicate.error()==ctdb::error::duplicate_key);
    CHECK(db.replace<"t">(1,{1,"b",4,"w"}));
    CHECK(db.insert<"t">({5,"c",3,"z"}));
    CHECK(table.with_unique<^^T::row_type::email>({0,"b",{},{}},[](auto row){CHECK(row.id==1);}));
    CHECK((table.with_unique<^^T::row_type::region,^^T::row_type::tag>({0,{},3,"z"},[](auto row){CHECK(row.id==5);})));
    duplicate=db.replace<"t">(5,{5,"b",3,"z"});
    CHECK(!duplicate && duplicate.error()==ctdb::error::duplicate_key);
    duplicate=db.replace<"t">(5,{5,"d",4,"w"});
    CHECK(!duplicate && duplicate.error()==ctdb::error::duplicate_key);
    CHECK(table.with_unique<^^T::row_type::email>({0,"c",{},{}},[](auto row){CHECK(row.id==5);}));
    CHECK(db.insert<"t">({6,"d",6,"q"}));
    CHECK(db.erase<"t">(1));CHECK(db.insert<"t">({7,"b",4,"w"}));
}
int main(int argc,char** argv) {
    char directory[]="/dev/shm/ctdb-unique-XXXXXX";CHECK(::mkdtemp(directory));
    auto const wal_path=std::string(directory)+"/wal",snapshot_path=std::string(directory)+"/snapshot";
    auto const corrupt_path=std::string(directory)+"/corrupt",baseline_path=std::string(directory)+"/baseline";
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        ctdb::transactional_database<C,8192,16> db;
        if(!script)CHECK(db.create(wal_path));
        oracle(db,script);
        if(!script) {CHECK(db.close());CHECK(::unlink(wal_path.c_str())==0);}
        CHECK(::rmdir(directory)==0);return 0;
    }
    {
        allocation_probe::scope allocations;
        collisions();replacement_indexes();
        ctdb::database<C,16> memory;test_rows(memory);
        ctdb::persistent_database<C,16> snapshot,restored;test_rows(snapshot);
        CHECK(snapshot.checkpoint(snapshot_path));CHECK(restored.restore(snapshot_path));
        auto bad=restored.insert<"t">({5,"b",4,"q"});CHECK(!bad && bad.error()==ctdb::error::duplicate_key);
        ctdb::transactional_database<C,8192,16> wal;CHECK(wal.create(wal_path));CHECK(wal.begin());test_rows(wal);CHECK(wal.commit());
        execute<"UPDATE t SET email='same' WHERE id<>3 RETURNING id",true>(wal);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.email=="b");}));
        execute<"INSERT INTO t VALUES(5,'new',4,'q'),(6,'a',5,'r') RETURNING id",true>(wal);
        CHECK(!wal.get_table<"t">().contains(5));
        execute<"INSERT INTO t VALUES(5,'b',4,'q') ON CONFLICT(email) DO UPDATE SET region=excluded.region,tag=excluded.tag RETURNING id">(wal);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.region==4 && row.tag=="q");}));
        execute<"INSERT INTO t VALUES(5,'c',4,'q') ON CONFLICT(tag,region) DO UPDATE SET email=excluded.email RETURNING id">(wal);
        execute<"INSERT INTO t VALUES(6,'a',8,'s') ON CONFLICT DO NOTHING RETURNING id">(wal);
        CHECK(!wal.get_table<"t">().contains(6));
        execute<"INSERT INTO t VALUES(6,'a',8,'s') ON CONFLICT(id) DO NOTHING RETURNING id",true>(wal);
        execute<"INSERT INTO t VALUES(6,'q',NULL,NULL) ON CONFLICT(region,tag) DO NOTHING RETURNING id">(wal);
        CHECK(!wal.get_table<"t">().contains(6));
        CHECK(wal.close());CHECK(wal.open(wal_path));CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(wal_path));
        CHECK(wal.begin());bad=wal.insert<"t">({5,"c",9,"n"});CHECK(!bad && bad.error()==ctdb::error::duplicate_key);CHECK(wal.rollback());CHECK(wal.close());
        using Integrity=ctdb::sql::create_table<"CREATE TABLE integrity(id INTEGER PRIMARY KEY,n INTEGER NOT NULL UNIQUE)">;
        using IC=ctdb::sql::catalog<Integrity>;
        ctdb::persistent_database<IC,4> original,recovered;
        CHECK(original.insert<"integrity">({1,10}));CHECK(original.insert<"integrity">({2,20}));CHECK(original.checkpoint(corrupt_path));
        CHECK(recovered.insert<"integrity">({3,30}));
        CHECK(storage_fixture::overwrite_last_i32(corrupt_path.c_str(),10,8));
        auto corrupt=recovered.restore(corrupt_path);CHECK(!corrupt && corrupt.error()==ctdb::storage_error::constraint_violation);
        CHECK(recovered.get_table<"integrity">().size()==1 && recovered.get_table<"integrity">().contains(3));
        ctdb::transactional_database<IC,1024,4> base;CHECK(base.create(baseline_path));CHECK(base.begin());
        CHECK(base.insert<"integrity">({1,10}));CHECK(base.insert<"integrity">({2,20}));CHECK(base.commit());CHECK(base.compact());CHECK(base.close());
        CHECK(storage_fixture::overwrite_last_i32(baseline_path.c_str(),10,16));
        corrupt=base.open(baseline_path);CHECK(!corrupt && corrupt.error()==ctdb::storage_error::constraint_violation);

    }
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    for(auto const& path:{wal_path,snapshot_path,corrupt_path,baseline_path})CHECK(::unlink(path.c_str())==0);
    CHECK(::rmdir(directory)==0);
}
