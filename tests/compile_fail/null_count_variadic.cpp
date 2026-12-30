#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT num_nulls(VARIADIC n) AS v FROM t",ctdb::sql::catalog<T>> invalid;
