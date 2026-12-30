#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT id FROM t LIMIT ($1+$2)",ctdb::sql::catalog<T>> invalid;
