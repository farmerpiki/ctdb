#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL)">;
ctdb::sql::statement<"INSERT INTO items VALUES (1,2) ON CONFLICT DO UPDATE SET amount=2",ctdb::sql::catalog<T>> invalid;
