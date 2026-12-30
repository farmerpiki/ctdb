#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)
using Items=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER DEFAULT 7 PRIMARY KEY, amount SMALLINT NOT NULL DEFAULT -3, active BOOLEAN DEFAULT true NOT NULL, label TEXT NOT NULL DEFAULT 'it''s ready')",32>;
using Copies=ctdb::sql::create_table<"CREATE TABLE copies (id INTEGER PRIMARY KEY, amount SMALLINT DEFAULT 12 NOT NULL, active BOOLEAN NOT NULL DEFAULT false, label TEXT DEFAULT '' NOT NULL)",32>;
using Generated=ctdb::sql::create_table<"CREATE TABLE generated (id SERIAL PRIMARY KEY, amount INTEGER DEFAULT 42 NOT NULL)">;
using Schema=ctdb::sql::catalog<Items,Copies,Generated>;
using DB=ctdb::transactional_database<Schema,4096,32,32,32>;
using Changed=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER DEFAULT 8 PRIMARY KEY, amount SMALLINT NOT NULL DEFAULT -3, active BOOLEAN DEFAULT true NOT NULL, label TEXT NOT NULL DEFAULT 'it''s ready')",32>;
static_assert(ctdb::detail::disk::schema_id<Schema>() != ctdb::detail::disk::schema_id<ctdb::sql::catalog<Changed,Copies,Generated>>());
template<ctdb::sql::fixed_string SQL> void statement(DB& db,bool script,char const* label) {
    using Statement=ctdb::sql::statement<SQL,Schema>;
    std::print("{}CASE {}\n",script?"\\echo ":"",label);
    if(script)std::print("{};\n", SQL.view());
    else {
        typename Statement::template workspace<32> work;
        allocation_probe::scope counting;
        CHECK(Statement{}.execute(db,{},work,[](auto row){
            if constexpr(requires{row.label;})std::print("{}|{}|{}|{}\n", row.id,int(row.amount),row.active?"t":"f",row.label);
            else std::print("{}|{}\n", row.id,row.amount);
        }));
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
}
int main(int argc,char**argv) {
    const bool script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    char dir[]="/dev/shm/ctdb-defaults-XXXXXX";CHECK(::mkdtemp(dir));const auto path=std::string(dir)+"/wal";
    DB db(ctdb::wal_options{.preallocate_bytes=4096});CHECK(db.create(path));
    if(script) {
        std::print("{};\n", Items::sql_text);
        std::print("{};\n", Copies::sql_text);
        std::print("{};\n", Generated::sql_text);
    }
    statement<"INSERT INTO items DEFAULT VALUES RETURNING *">(db,script,"default_values");
    statement<"INSERT INTO items (id) VALUES (8),(9) RETURNING *">(db,script,"omitted_defaults");
    statement<"INSERT INTO items VALUES (10,DEFAULT,DEFAULT,DEFAULT) RETURNING *">(db,script,"explicit_defaults");
    statement<"INSERT INTO items VALUES (11,5,false,'custom') RETURNING *">(db,script,"explicit_values");
    statement<"UPDATE items SET amount=DEFAULT,active=DEFAULT,label=DEFAULT WHERE id=11 RETURNING *">(db,script,"update_defaults");
    statement<"INSERT INTO items (id) VALUES (11) ON CONFLICT(id) DO UPDATE SET amount=DEFAULT,active=DEFAULT,label=DEFAULT RETURNING *">(db,script,"upsert_defaults");
    statement<"INSERT INTO copies (id) SELECT id FROM items WHERE id=8 RETURNING *">(db,script,"select_defaults");
    statement<"WITH changed AS (UPDATE items SET amount=DEFAULT WHERE id=9 RETURNING id) INSERT INTO copies (id) SELECT id FROM changed RETURNING *">(db,script,"cte_defaults");
    statement<"INSERT INTO generated DEFAULT VALUES RETURNING *">(db,script,"sequence_and_literal");
    statement<"INSERT INTO generated VALUES (DEFAULT,DEFAULT) RETURNING *">(db,script,"both_defaults");
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));
    if(!script) {
        CHECK(db.get_table<"items">().size()==5);
        CHECK(db.get_table<"items">().with_key(11,[](auto const& row){CHECK(row.amount==-3 && row.active && row.label=="it's ready");}));
        // Recovery skips unused values in the durable sequence lookahead.
        CHECK(db.nextval<"generated","id">()==33);
        using Duplicate=ctdb::sql::statement<"INSERT INTO items DEFAULT VALUES RETURNING *",Schema>;
        Duplicate::workspace<1> duplicate;
        const auto rejected=Duplicate{}.execute(db,{},duplicate,[](auto){CHECK(false);});
        CHECK(!rejected && rejected.error().record==ctdb::error::duplicate_key);
        CHECK(db.get_table<"items">().size()==5);
        ctdb::persistent_database<Schema,32,32,32> snapshot;
        CHECK(db.get_table<"items">().with_key(11,[&](auto row){CHECK(snapshot.insert<"items">(row));}));
        const auto snapshot_path=std::string(dir)+"/snapshot";
        CHECK(snapshot.checkpoint(snapshot_path));CHECK(snapshot.restore(snapshot_path));
        CHECK(snapshot.get_table<"items">().with_key(11,[](auto row){CHECK(row.label=="it's ready" && row.amount==-3 && row.active);}));
        CHECK(::unlink(snapshot_path.c_str())==0);
        using BadDB=ctdb::transactional_database<ctdb::sql::catalog<Changed,Copies,Generated>,4096,32,32,32>;
        CHECK(db.close());
        BadDB other;CHECK(other.open(path).error()==ctdb::storage_error::schema_mismatch);
    }
    CHECK(db.close());CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(dir)==0);
}
