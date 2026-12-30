#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT a.id FROM t a JOIN t b ON true JOIN t a ON true",ctdb::sql::catalog<T>> invalid;
