#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NOT NULL, label TEXT NOT NULL)">;
ctdb::sql::statement<"INSERT INTO items AS t VALUES (1,2,'x') ON CONFLICT(id) DO UPDATE SET amount=items.amount",ctdb::sql::catalog<T>> invalid;
