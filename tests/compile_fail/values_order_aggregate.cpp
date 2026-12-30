#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"VALUES(1) ORDER BY SUM(1)",ctdb::sql::catalog<T>> invalid;
