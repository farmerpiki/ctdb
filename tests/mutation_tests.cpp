#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
using Items = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)", 32>;
using Archive = ctdb::sql::create_table<"CREATE TABLE archive (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)", 32>;
using Schema = ctdb::sql::catalog<Items, Archive>;
using DB = ctdb::transactional_database<Schema, 4096, 16, 16>;
using Insert = ctdb::sql::statement<"INSERT INTO items (id, label, amount) VALUES (4, 'fresh', 40) RETURNING id, label, amount", Schema>;
using Update = ctdb::sql::statement<"UPDATE items SET amount = amount + $1, label = $2 WHERE id = $3 RETURNING id, label, amount", Schema>;
using Delete = ctdb::sql::statement<"DELETE FROM items WHERE amount <= $1 RETURNING id, label, amount", Schema>;
using UpdateAlias = ctdb::sql::statement<"UPDATE items AS i SET amount = i.amount + $1 WHERE i.id IN (1, 3) RETURNING i.id, i.label, i.amount", Schema>;
using DeleteAlias = ctdb::sql::statement<"DELETE FROM items i WHERE i.amount BETWEEN 15 AND 30 RETURNING i.*", Schema>;
using InsertAlias = ctdb::sql::statement<"INSERT INTO items AS i (id,label,amount) VALUES (4,'new',40) RETURNING i.id,i.label,i.amount", Schema>;
using NoReturnUpdate = ctdb::sql::statement<"UPDATE items i SET amount = i.amount + 1 WHERE i.id = 1;", Schema>;
using NoReturnDelete = ctdb::sql::statement<"DELETE FROM items AS i WHERE i.id NOT IN (1,3);", Schema>;
using NoReturnInsert = ctdb::sql::statement<"INSERT INTO items (id,label,amount) VALUES (4,'new',40);", Schema>;
using NoReturnSelect = ctdb::sql::statement<"INSERT INTO archive (id,label,amount) SELECT id,label,amount FROM items;", Schema>;
using Combined = ctdb::sql::statement<R"SQL(
WITH changed AS (
    UPDATE items SET amount = amount + $1, label = $2 WHERE id = $3 RETURNING *
), removed AS (
    DELETE FROM items WHERE id = $4 RETURNING *
), added AS (
    INSERT INTO archive (id, label, amount) SELECT id, label, amount FROM removed
    RETURNING id AS archived_id, label, amount
)
SELECT archived_id AS id, label, amount FROM added
)SQL", Schema>;
using Snapshot = ctdb::sql::statement<"WITH u AS (UPDATE items SET amount = 99 WHERE id = 1 RETURNING id) SELECT id, label, amount FROM items WHERE id = 1", Schema>;
using ReadOnly = ctdb::sql::statement<"WITH available AS (SELECT id, label, amount FROM items WHERE amount >= 20) SELECT id, label, amount FROM available ORDER BY amount DESC", Schema>;
using Duplicate = ctdb::sql::statement<"WITH u AS (UPDATE items SET amount = 99 WHERE id = 1 RETURNING id) INSERT INTO archive (id, label, amount) VALUES (5, 'first', 5), (5, 'duplicate', 6) RETURNING *", Schema>;
using Overlap = ctdb::sql::statement<"WITH u AS (UPDATE items SET amount = 99 WHERE id = 1 RETURNING id) DELETE FROM items WHERE id = 1 RETURNING *", Schema>;
using ReadItems = ctdb::sql::query<"SELECT id, label, amount FROM items", Schema>;
using ReadArchive = ctdb::sql::query<"SELECT id, label, amount FROM archive", Schema>;
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__); } } while (false)
bool fail_sync{};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) { if (fail_sync) { fail_sync = false; errno = EIO; return -1; } return __real_fsync(fd); }
void seed(DB& db) {
    CHECK(db.begin());
    for (int i = 1; i <= 16; ++i) {
        if (db.get_table<"archive">().contains(i)) CHECK(db.erase<"archive">(i));
        if (db.get_table<"items">().contains(i)) CHECK(db.erase<"items">(i));
    }
    CHECK(db.insert<"items">({1, "first", 10})); CHECK(db.insert<"items">({2, "move", 20})); CHECK(db.insert<"items">({3, "third", 30}));
    CHECK(db.commit());
}
void verify_original(DB const& db) {
    CHECK(db.get_table<"items">().size() == 3); CHECK(db.get_table<"archive">().size() == 0);
    CHECK(db.get_table<"items">().with_key(1, [](auto r) { CHECK(r.amount == 10 && r.label == "first"); }));
}
void exercise(DB& db, char const* path) {
    static_assert(std::same_as<decltype(Combined::parameters::p1), std::optional<std::int32_t>>);
    static_assert(std::same_as<decltype(Combined::parameters::p2), std::optional<std::string_view>>);
    static_assert(std::same_as<decltype(Combined::parameters::p3), std::optional<std::int64_t>>);
    static_assert(std::same_as<decltype(Combined::result_type::label), std::string_view>);
    seed(db); NoReturnUpdate::workspace<16> no_return;
    CHECK(NoReturnUpdate{}.execute(db, {}, no_return, [](auto){ CHECK(false); }));
    CHECK(db.get_table<"items">().with_key(1, [](auto row){ CHECK(row.amount==11); }));
    Combined::workspace<16> work;
    seed(db); auto sequence = db.committed_sequence(); unsigned count{};
    CHECK(Combined{}.execute(db, {.p1 = 7, .p2 = "changed", .p3 = 1, .p4 = 2}, work, [&](auto row) {
        CHECK(!db.in_transaction()); CHECK(db.committed_sequence() == sequence + 1);
        CHECK(row.id == 2 && row.label == "move" && row.amount == 20); ++count;
    }));
    CHECK(count == 1); CHECK(db.get_table<"items">().size() == 2); CHECK(db.get_table<"archive">().size() == 1);
    db.get_table<"items">().with_key(1, [](auto row) { CHECK(row.label == "changed" && row.amount == 17); });
    CHECK(db.close()); CHECK(db.open(path)); CHECK(db.get_table<"archive">().size() == 1);
    CHECK(db.compact()); CHECK(db.close()); CHECK(db.open(path)); CHECK(db.committed_sequence() == sequence + 1);
    seed(db); Snapshot::workspace<16> snapshot;
    CHECK(Snapshot{}.execute(db, {}, snapshot, [](auto row) { CHECK(row.id == 1 && row.amount == 10); }));
    db.get_table<"items">().with_key(1, [](auto row) { CHECK(row.amount == 99); });
    seed(db); sequence = db.committed_sequence(); count = 0;
    Duplicate::workspace<16> duplicate;
    auto failed = Duplicate{}.execute(db, {}, duplicate, [&](auto) { ++count; });
    CHECK(!failed && failed.error().record == ctdb::error::duplicate_key); CHECK(count == 0);
    CHECK(db.committed_sequence() == sequence); verify_original(db);
    Overlap::workspace<16> overlap;
    failed = Overlap{}.execute(db, {}, overlap, [&](auto) { ++count; });
    CHECK(!failed && failed.error().record == ctdb::error::overlapping_mutation); verify_original(db);
    Delete::workspace<1> small;
    failed = Delete{}.execute(db, {.p1 = 30}, small, [&](auto) { ++count; });
    CHECK(!failed && failed.error().record == ctdb::error::workspace_exhausted); verify_original(db);
    Update::workspace<16> update;
    failed = Update{}.execute(db, {.p1 = 2147483647, .p2 = "overflow", .p3 = 1}, update, [&](auto) { ++count; });
    CHECK(!failed && failed.error().record == ctdb::error::numeric_overflow); verify_original(db);
    {
        using Subtract=ctdb::sql::statement<"UPDATE items SET amount=amount-$1 WHERE id=1 RETURNING amount",Schema>;
        Subtract::workspace<1> subtract;
        for (auto initial:{INT32_MIN,INT32_MAX}) {
            CHECK(db.begin());CHECK(db.replace<"items">(1,{1,"first",initial}));CHECK(db.commit());
            const auto delta=initial==INT32_MIN ? 1 : -1;
            failed=Subtract{}.execute(db,{.p1=delta},subtract,[&](auto){++count;});
            CHECK(!failed && failed.error().record==ctdb::error::numeric_overflow);
            db.get_table<"items">().with_key(1,[&](auto row){CHECK(row.amount==initial);});
            CHECK(Subtract{}.execute(db,{.p1=-delta},subtract,[&](auto row){CHECK(row.amount==initial+delta);}));
        }
        seed(db);
    }
    failed = Update{}.execute(db, {.p1 = 1, .p2 = "this text is far too long for the bounded field storage", .p3 = 1}, update, [&](auto) { ++count; });
    CHECK(!failed && failed.error().record == ctdb::error::text_too_long); verify_original(db);
    CHECK(db.begin()); failed = Combined{}.execute(db, {.p1=1,.p2="x",.p3=1,.p4=2}, work, [&](auto) { ++count; });
    CHECK(!failed && failed.error().storage == ctdb::storage_error::transaction_active); CHECK(db.rollback());
    fail_sync = true;
    failed = Combined{}.execute(db, {.p1=1,.p2="x",.p3=1,.p4=2}, work, [&](auto) { ++count; });
    CHECK(!failed && failed.error().storage == ctdb::storage_error::durability_uncertain);
    CHECK(count == 0 && db.needs_recovery()); CHECK(db.close()); CHECK(db.open(path));
    CHECK(db.get_table<"items">().size() == 2 && db.get_table<"archive">().size() == 1);
    seed(db); ReadOnly::workspace<16> read; count = 0; sequence = db.committed_sequence();
    CHECK(ReadOnly{}.execute(db, {}, read, [&](auto row) { CHECK(row.id == (count == 0 ? 3 : 2)); ++count; }));
    CHECK(count == 2 && db.committed_sequence() == sequence);
    std::array<char, 300> small_path{}; CHECK(ctdb::detail::disk::c_string(small_path, {path, ".small"}));
    ctdb::transactional_database<Schema, 64, 16, 16> small_log;
    CHECK(small_log.create(small_path.data()));
    CHECK(small_log.begin()); CHECK(small_log.insert<"items">({1, "first", 10})); CHECK(small_log.commit());
    CHECK(small_log.begin()); CHECK(small_log.insert<"items">({2, "move", 20})); CHECK(small_log.commit());
    failed = Combined{}.execute(small_log, {.p1=1,.p2="x",.p3=1,.p4=2}, work, [](auto) { CHECK(false); });
    CHECK(!failed && failed.error().record == ctdb::error::transaction_capacity);
    CHECK(small_log.committed_sequence() == 2 && small_log.get_table<"items">().size() == 2);
    CHECK(small_log.get_table<"archive">().size() == 0);
    small_log.get_table<"items">().with_key(1, [](auto row) { CHECK(row.amount == 10 && row.label == "first"); });
    CHECK(small_log.close()); CHECK(::unlink(small_path.data()) == 0);
}
void boolean_filters(char const* base_path) {
    using Flags = ctdb::sql::create_table<"CREATE TABLE flags (id BIGINT PRIMARY KEY, enabled BOOLEAN NOT NULL)">;
    using Catalog = ctdb::sql::catalog<Flags>;
    using Disable = ctdb::sql::statement<"UPDATE flags SET enabled = FALSE WHERE enabled RETURNING id", Catalog>;
    using Remove = ctdb::sql::statement<"DELETE FROM flags WHERE enabled IS NOT TRUE RETURNING id", Catalog>;
    std::array<char, 300> path{};
    CHECK(ctdb::detail::disk::c_string(path, {base_path, ".flags"}));
    ctdb::transactional_database<Catalog, 4096, 2> db;
    CHECK(db.create(path.data()));
    CHECK(db.begin());
    CHECK(db.insert<"flags">({1,true})); CHECK(db.insert<"flags">({2,false}));
    CHECK(db.commit());
    Disable::workspace<2> update;
    unsigned count{};
    CHECK(Disable{}.execute(db, {}, update, [&](auto row) { CHECK(row.id == 1); ++count; }));
    CHECK(count == 1);
    CHECK(db.close()); CHECK(db.open(path.data()));
    CHECK(db.get_table<"flags">().with_key(1, [](auto row) { CHECK(!row.enabled); }));
    Remove::workspace<2> remove;
    count = 0;
    CHECK(Remove{}.execute(db, {}, remove, [&](auto row) { CHECK(row.id == 1 || row.id == 2); ++count; }));
    CHECK(count == 2 && db.get_table<"flags">().size() == 0);
    CHECK(db.close()); CHECK(db.open(path.data()));
    CHECK(db.get_table<"flags">().size() == 0);
    CHECK(db.close()); CHECK(::unlink(path.data()) == 0);
}
void print(auto row) { std::print("{}|{}|{}\n", static_cast<long long>(row.id),row.label,row.amount); }
template<class Statement> void differential(DB& db, bool script, char const* label, typename Statement::parameters params, char const* arguments) {
    if (script) {
        std::print("TRUNCATE items, archive; INSERT INTO items VALUES(1,'first',10),(2,'move',20),(3,'third',30);\n");
        std::print("\\echo CASE {}\nPREPARE fixture AS {};\nEXECUTE fixture{};\nDEALLOCATE fixture;\n", label,Statement::sql_text,arguments);
        std::print("\\echo CASE state_{}_items\nSELECT id,label,amount FROM items;\n\\echo CASE state_{}_archive\nSELECT id,label,amount FROM archive;\n", label,label);
    } else {
        seed(db); typename Statement::template workspace<16> work;
        std::print("CASE {}\n", label); CHECK(Statement{}.execute(db, params, work, [](auto row) { print(row); }));
        std::print("CASE state_{}_items\n", label); ReadItems{}.for_each(db.view(), [](auto r) { print(r); });
        std::print("CASE state_{}_archive\n", label); ReadArchive{}.for_each(db.view(), [](auto r) { print(r); });
    }
}
int main(int argc, char** argv) {
    char directory[] = "/dev/shm/ctdb-mutations-XXXXXX"; CHECK(::mkdtemp(directory));
    std::array<char, 256> path{}; CHECK(ctdb::detail::disk::c_string(path, {directory, "/data.wal"}));
    static DB db; CHECK(db.create(path.data()));
    if (argc == 2) {
        bool script = std::string_view(argv[1]) == "--postgres-script";
        if (script) std::print("{};\n{};\n", Items::sql_text,Archive::sql_text);
        differential<Insert>(db, script, "insert", {}, "");
        differential<Update>(db, script, "update", {.p1=7,.p2="changed",.p3=1}, "(7,'changed',1)");
        differential<Delete>(db, script, "delete", {.p1=20}, "(20)");
        differential<UpdateAlias>(db, script, "update_alias", {.p1=7}, "(7)");
        differential<DeleteAlias>(db, script, "delete_alias", {}, "");
        differential<InsertAlias>(db, script, "insert_alias", {}, "");
        differential<NoReturnUpdate>(db, script, "update_no_return", {}, "");
        differential<NoReturnDelete>(db, script, "delete_no_return", {}, "");
        differential<NoReturnInsert>(db, script, "insert_no_return", {}, "");
        differential<NoReturnSelect>(db, script, "insert_select_no_return", {}, "");
        differential<Combined>(db, script, "combined", {.p1=7,.p2="changed",.p3=1,.p4=2}, "(7,'changed',1,2)");
        differential<Snapshot>(db, script, "snapshot", {}, "");
        differential<ReadOnly>(db, script, "ordered_cte", {}, "");
    } else {
        { allocation_probe::scope scope; exercise(db, path.data()); boolean_filters(path.data()); }
        CHECK(allocation_probe::observed.cpp_allocations == 0 && allocation_probe::observed.c_allocations == 0 && allocation_probe::observed.deallocations == 0);
        seed(db); Insert::workspace<16> work;
        try { (void)Insert{}.execute(db, {}, work, [](auto) { throw 42; }); CHECK(false); } catch (int) { CHECK(db.get_table<"items">().contains(4)); CHECK(!db.in_transaction()); }
        std::print("SQL mutation/CTE transactions: zero measured allocations; {}\n", failures ? "FAILED" : "passed");
    }
    CHECK(db.close()); ::unlink(path.data()); CHECK(::rmdir(directory) == 0);
    return failures ? 1 : 0;
}
