#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT (1,2) IN ((1,2),ROW(3)) AS v",ctdb::sql::catalog<T>> invalid;
