#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(b BIT(4))">;using Q=ctdb::sql::query<"SELECT b & 1 FROM t",ctdb::sql::catalog<T>>;Q rejected;
