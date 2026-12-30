#include <ctdb/api.hpp>
using T = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, amount INTEGER NOT NULL)">;
ctdb::sql::statement<"WITH changed AS (UPDATE items SET amount = 1) SELECT * FROM changed", ctdb::sql::catalog<T>> invalid;
