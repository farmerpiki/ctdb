#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT 1::bigint::boolean AS v FROM t",ctdb::sql::catalog<T>> invalid;
