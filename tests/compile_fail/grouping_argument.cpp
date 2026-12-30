#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER)",8>;
using Q=ctdb::sql::query<"SELECT a,grouping(b) FROM t GROUP BY ROLLUP(a)",ctdb::sql::catalog<T>>;
Q q;
