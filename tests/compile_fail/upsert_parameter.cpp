#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL, label TEXT NOT NULL)">;
ctdb::sql::statement<"INSERT INTO items VALUES (1,2,'x') ON CONFLICT(id) DO UPDATE SET amount=$1 WHERE items.label=$1",ctdb::sql::catalog<T>> invalid;
