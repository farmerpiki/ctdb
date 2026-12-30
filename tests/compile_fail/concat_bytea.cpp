#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT concat('x',CAST('x' AS BYTEA))",C> invalid;
