#ifndef CTDB_USE_MODULES
#include <cstdlib>
#include <print>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "storage_fixture.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"foreign key line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using P=ctdb::sql::create_table<"CREATE TABLE p(id INTEGER PRIMARY KEY,a INTEGER,b VARCHAR(3),code CHAR(3) UNIQUE,UNIQUE(a,b))",32>;
using C=ctdb::sql::create_table<R"(CREATE TABLE c(id INTEGER PRIMARY KEY,x INTEGER,y VARCHAR(3),tag CHAR(3) REFERENCES p(code),
    CONSTRAINT pair FOREIGN KEY(y,x) REFERENCES p(b,a) MATCH FULL ON UPDATE NO ACTION ON DELETE RESTRICT))",32>;
using S=ctdb::sql::create_table<"CREATE TABLE s(id INTEGER PRIMARY KEY,x INTEGER,y VARCHAR(3),FOREIGN KEY(x,y) REFERENCES p(a,b) MATCH SIMPLE)",32>;
using Schema=ctdb::sql::catalog<P,C,S>;
template<class DB> void populate(DB& db) {
    CHECK(db.template insert<"p">({1,1,"abc","key"}));
    CHECK(db.template insert<"p">({2,2,"def","two"}));
    // Assignment normalization is applied before both outgoing and incoming checks.
    CHECK(db.template insert<"c">({1,1,"abc   ","key   "}));
    CHECK(db.template insert<"c">({2,{},{},{}}));
    CHECK(db.template insert<"s">({1,99,{}}));
    CHECK(!db.template insert<"c">({3,{},"abc",{}}));
    CHECK(!db.template insert<"c">({3,1,{},{}}));
    auto missing=db.template insert<"c">({3,7,"abc",{}});
    CHECK(!missing && missing.error()==ctdb::error::foreign_key_violation);
    auto referenced=db.template erase<"p">(1);CHECK(!referenced && referenced.error()==ctdb::error::referenced_row);
    CHECK(!db.template replace<"p">(1,{1,2,"abc","key"}));
    CHECK(!db.template replace<"p">(1,{1,1,"abc","new"}));
    CHECK(db.template replace<"p">(1,{1,1,"abc   ","key   "}));
    CHECK(db.template replace<"p">(2,{2,3,"new","two"}));
    CHECK(db.template insert<"c">({3,3,"new","two"}));
    CHECK(db.template erase<"c">(3));CHECK(db.template erase<"p">(2));
}
void self_references() {
    using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER UNIQUE,parent INTEGER REFERENCES t(n),root INTEGER REFERENCES t)">;
    using Catalog=ctdb::sql::catalog<T>;
    ctdb::database<Catalog,8> db;
    CHECK(db.insert<"t">({1,10,10,1}));
    CHECK(!db.replace<"t">(1,{1,20,10,1}));
    CHECK(db.replace<"t">(1,{1,20,20,1}));
    CHECK(db.insert<"t">({2,30,20,1}));
    CHECK(!db.replace<"t">(1,{1,40,40,1}));CHECK(!db.erase<"t">(1));
    CHECK(db.erase<"t">(2));CHECK(db.erase<"t">(1));
}
void borrowed_keys() {
    using Wide=ctdb::sql::create_table<"CREATE TABLE wide(id INTEGER PRIMARY KEY,FOREIGN KEY(x,y) REFERENCES p(a,b),x INTEGER,y VARCHAR(8))",32>;
    using Catalog=ctdb::sql::catalog<P,Wide>;
    ctdb::database<Catalog,4,4> db;
    CHECK(db.insert<"p">({1,1,"abc","key"}));
    CHECK(!db.insert<"wide">({1,1,"abcx"}));
    // VARCHAR equality preserves spaces that fit the child's own declaration.
    CHECK(!db.insert<"wide">({1,1,"abc "}));
    CHECK(db.insert<"wide">({1,1,"abc"}));
}
void recovery(std::string const& snapshot,std::string const& wal) {
    using Parent=ctdb::sql::create_table<"CREATE TABLE p(id INTEGER PRIMARY KEY,n INTEGER NOT NULL UNIQUE)">;
    using Child=ctdb::sql::create_table<"CREATE TABLE c(id INTEGER PRIMARY KEY,n INTEGER NOT NULL REFERENCES p(n))">;
    using Full=ctdb::sql::create_table<"CREATE TABLE c(id INTEGER PRIMARY KEY,n INTEGER NOT NULL REFERENCES p(n) MATCH FULL)">;
    using Catalog=ctdb::sql::catalog<Parent,Child>;
    static_assert(ctdb::detail::disk::schema_id<Catalog>()!=ctdb::detail::disk::schema_id<ctdb::sql::catalog<Parent,Full>>());
    allocation_probe::scope allocations;
    ctdb::persistent_database<Catalog,4,4> disk,restored;
    CHECK(disk.insert<"p">({1,10}));CHECK(disk.insert<"c">({1,10}));CHECK(disk.checkpoint(snapshot));
    CHECK(storage_fixture::overwrite_last_i32(snapshot.c_str(),99,8));
    auto result=restored.restore(snapshot);CHECK(!result && result.error()==ctdb::storage_error::constraint_violation);
    CHECK(restored.get_table<"p">().size()==0);
    ctdb::transactional_database<Catalog,4096,4,4> journal;
    CHECK(journal.create(wal));CHECK(journal.begin());CHECK(journal.insert<"p">({1,10}));CHECK(journal.insert<"c">({1,10}));
    CHECK(journal.commit());CHECK(journal.compact());CHECK(journal.close());
    CHECK(storage_fixture::overwrite_last_i32(wal.c_str(),99,16));
    result=journal.open(wal);CHECK(!result && result.error()==ctdb::storage_error::constraint_violation);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
int main() {
    char directory[]="/dev/shm/ctdb-foreign-XXXXXX";CHECK(::mkdtemp(directory));
    auto const snapshot=std::string(directory)+"/snapshot",wal=std::string(directory)+"/wal";
    {
        allocation_probe::scope allocations;
        ctdb::database<Schema,8,8,8> memory;populate(memory);self_references();borrowed_keys();
        ctdb::persistent_database<Schema,8,8,8> disk,loaded;populate(disk);
        CHECK(disk.checkpoint(snapshot));CHECK(loaded.restore(snapshot));CHECK(!loaded.erase<"p">(1));
        ctdb::transactional_database<Schema,8192,8,8,8> journal;
        CHECK(journal.create(wal));CHECK(journal.begin());populate(journal);CHECK(journal.commit());
        using Update=ctdb::sql::statement<"UPDATE p SET a=9 WHERE id=1 RETURNING a",Schema>;
        Update::workspace<8> work;
        auto result=Update{}.execute(journal,{},work,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==ctdb::error::referenced_row);
        using Insert=ctdb::sql::statement<"INSERT INTO c(id,x,y) VALUES (5,1,'abc'),(6,99,'abc') RETURNING id",Schema>;
        Insert::workspace<8> inserts;CHECK(!Insert{}.execute(journal,{},inserts,[](auto){CHECK(false);}));
        CHECK(!journal.get_table<"c">().contains(5));
        CHECK(journal.close());CHECK(journal.open(wal));CHECK(journal.begin());CHECK(!journal.erase<"p">(1));CHECK(journal.rollback());
        CHECK(journal.compact());CHECK(journal.close());CHECK(journal.open(wal));
        CHECK(journal.begin());CHECK(journal.erase<"c">(1));CHECK(journal.erase<"p">(1));CHECK(journal.commit());CHECK(journal.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(snapshot.c_str())==0);CHECK(::unlink(wal.c_str())==0);
    recovery(snapshot,wal);
    CHECK(::unlink(snapshot.c_str())==0);CHECK(::unlink(wal.c_str())==0);CHECK(::rmdir(directory)==0);
}
