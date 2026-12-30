#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(b BIT(4))">;
ctdb::sql::query<"SELECT b||B'0' FROM t GROUP BY b||B'1'",ctdb::sql::catalog<T>> rejected;
