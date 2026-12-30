#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT array_agg(id ORDER BY id) FROM t",ctdb::sql::catalog<T>> rejected;
