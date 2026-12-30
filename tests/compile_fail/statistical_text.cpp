#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)",8>;
using Q=ctdb::sql::query<"SELECT stddev_samp('x'::TEXT)",ctdb::sql::catalog<T>>;
Q q;
