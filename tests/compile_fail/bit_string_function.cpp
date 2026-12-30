#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(b BIT(4))">;using Q=ctdb::sql::query<"SELECT lower(b) FROM t",ctdb::sql::catalog<T>>;Q rejected;
