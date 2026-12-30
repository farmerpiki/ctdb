#include <ctdb/api.hpp>
using T = ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, amount INTEGER NOT NULL)">;
ctdb::sql::statement<"UPDATE items AS i SET amount = items.amount RETURNING *", ctdb::sql::catalog<T>> invalid;
