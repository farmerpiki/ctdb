#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>;
using Q=ctdb::sql::query<"SELECT substring(id SIMILAR '%' ESCAPE '#') FROM t",C>;
static_assert(sizeof(Q));
