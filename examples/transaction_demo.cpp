#ifndef CTDB_USE_MODULES
#include <print>
#endif
#include <ctdb/api.hpp>

using Items = ctdb::sql::create_table<
    "CREATE TABLE items (id BIGINT PRIMARY KEY, name TEXT NOT NULL, stock INTEGER NOT NULL)", 64>;
using Events = ctdb::sql::create_table<
    "CREATE TABLE events (id BIGINT PRIMARY KEY, item BIGINT NOT NULL REFERENCES items(id), message TEXT NOT NULL)", 64>;
using Schema = ctdb::sql::catalog<Items, Events>;
using Query = ctdb::sql::query<"SELECT id, name, stock FROM items", Schema>;
int main(int argc, char** argv) {
    if (argc != 3) {
        std::print(stderr, "Usage: {} create|update|compact|read FILE.wal\n", argv[0]); return 1;
    }
    std::string_view mode = argv[1];
    if (mode != "create" && mode != "update" && mode != "compact" && mode != "read") return 1;
    static ctdb::transactional_database<Schema, 4096, 1024, 4096> db;
    auto opened = mode == "create" ? db.create(argv[2]) : db.open(argv[2]);
    if (!opened) { std::print(stderr, "Open error: {}\n", int(opened.error())); return 2; }
    if (mode == "compact" && !db.compact()) return 6;
    if (mode == "create" || mode == "update") {
        if (!db.begin()) return 3;
        bool changed;
        if (mode == "create")
            changed = db.insert<"items">({1, "sensor", 3}).has_value() &&
                      db.insert<"events">({1, 1, "created"}).has_value();
        else
            changed = db.replace<"items">(1, {1, "sensor", 4}).has_value() &&
                      db.insert<"events">({2, 1, "restocked"}).has_value();
        if (!changed) {
            auto rolled_back = db.rollback();
            std::print(stderr, "Edit failed; rollback {}\n", rolled_back ? "succeeded" : "failed"); return 4;
        }
        auto committed = db.commit();
        if (!committed) {
            std::print(stderr, "Commit error: {}; recover before deciding whether to retry\n", int(committed.error()));
            return 5;
        }
        std::print("Durable transaction {}\n", db.committed_sequence());
    }
    Query{}.for_each(db.view(), [](auto row) {
        std::print("{} {} stock={}\n", row.id,row.name,row.stock);
    });
}
