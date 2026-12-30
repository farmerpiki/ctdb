#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT * FROM generate_series(SUM(1),2)",ctdb::sql::catalog<T>> invalid;
