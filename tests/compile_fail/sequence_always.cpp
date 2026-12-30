#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, stamp INTEGER GENERATED ALWAYS AS IDENTITY)">;
ctdb::sql::statement<"INSERT INTO items VALUES (1,2)",ctdb::sql::catalog<T>> invalid;
