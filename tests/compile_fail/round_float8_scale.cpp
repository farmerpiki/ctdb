#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT ROUND(1.5::float8, 2)",ctdb::sql::catalog<T>> invalid;
