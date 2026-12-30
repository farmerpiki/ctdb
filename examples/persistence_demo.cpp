#ifndef CTDB_USE_MODULES
#include <print>
#endif
#include <ctdb/api.hpp>

using Items = ctdb::sql::create_table<R"SQL(
    CREATE TABLE items (id BIGINT PRIMARY KEY, name TEXT NOT NULL, stock INTEGER NOT NULL)
)SQL", 64>;
using Schema = ctdb::sql::catalog<Items>;
using Query = ctdb::sql::query<"SELECT id, name, stock FROM items WHERE stock > 0", Schema>;
int main(int argc, char** argv) {
    if (argc != 3 || (std::string_view(argv[1]) != "checkpoint" && std::string_view(argv[1]) != "restore")) {
        std::print(stderr, "Usage: {} checkpoint|restore FILE\ncheckpoint replaces FILE with demo data\n", argv[0]);
        return 1;
    }
    static ctdb::persistent_database<Schema, 1024> db;
    ctdb::storage_status result;
    if (std::string_view(argv[1]) == "checkpoint") {
        if (!db.insert<"items">({1, "sensor", 3}) || !db.insert<"items">({2, "cable", 10})) return 2;
        result = db.checkpoint(argv[2]);
    } else result = db.restore(argv[2]);
    if (!result) { std::print(stderr, "Storage error: {}\n", int(result.error())); return 3; }
    Query{}.for_each(db.view(), [](auto row) {
        std::print("{} {} stock={}\n", row.id,row.name,row.stock);
    });
}
