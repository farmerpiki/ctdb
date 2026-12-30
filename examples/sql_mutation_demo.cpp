#ifndef CTDB_USE_MODULES
#include <print>
#endif
#include <ctdb/api.hpp>
using Items = ctdb::sql::create_table<
    "CREATE TABLE items (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)", 64>;
using Archive = ctdb::sql::create_table<
    "CREATE TABLE archive (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)", 64>;
using Schema = ctdb::sql::catalog<Items, Archive>;
using MoveAndUpdate = ctdb::sql::statement<R"SQL(
    WITH changed AS (
        UPDATE items SET amount = amount + $1 WHERE id = $2 RETURNING *
    ), removed AS (
        DELETE FROM items WHERE id = $3 RETURNING *
    ), added AS (
        INSERT INTO archive (id, label, amount)
        SELECT id, label, amount FROM removed
        RETURNING id AS archived_id, label, amount
    )
    SELECT archived_id, label, amount FROM added
)SQL", Schema>;
int main(int argc, char** argv) {
    if (argc != 2) { std::print(stderr, "Usage: {} NEW_FILE.wal\n", argv[0]); return 1; }
    static ctdb::transactional_database<Schema, 4096, 128, 128> db;
    static MoveAndUpdate::workspace<128> workspace;
    if (!db.create(argv[1]) || !db.begin() ||
        !db.insert<"items">({1, "keep", 10}) || !db.insert<"items">({2, "archive", 20}) || !db.commit()) return 2;
    auto result = MoveAndUpdate{}.execute(db, {.p1 = 7, .p2 = 1, .p3 = 2}, workspace,
        [](MoveAndUpdate::result_type const& row) {
            std::print("archived={} label={} amount={}\n", row.archived_id,row.label,row.amount);
        });
    if (!result) {
        if (result.error().record) std::print(stderr, "Statement error: {}\n", int(*result.error().record));
        if (result.error().storage) std::print(stderr, "Storage error: {}\n", int(*result.error().storage));
        return 3;
    }
    std::print("All three SQL mutations committed together as transaction {}\n", db.committed_sequence());
    if (!db.compact()) return 4;
}
