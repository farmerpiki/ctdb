#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT array_agg(DISTINCT id) FROM t",ctdb::sql::catalog<T>> rejected;
