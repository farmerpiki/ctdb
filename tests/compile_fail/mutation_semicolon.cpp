#include <ctdb/api.hpp>
using T = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, label TEXT NOT NULL, amount INTEGER NOT NULL)">;
using Schema = ctdb::sql::catalog<T>;
ctdb::sql::statement<R"SQL(WITH d AS (DELETE FROM items RETURNING *;) SELECT * FROM d)SQL", Schema> invalid;
