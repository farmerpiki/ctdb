#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT 2 BETWEEN SYMMETRIC ASYMMETRIC 1 AND 3 AS v",ctdb::sql::catalog<T>> invalid;
