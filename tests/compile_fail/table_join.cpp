#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"TABLE t JOIN t AS other ON TRUE",ctdb::sql::catalog<T>> invalid;
