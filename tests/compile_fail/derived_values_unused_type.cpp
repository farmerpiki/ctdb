#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT 1 FROM (VALUES(1),(true)) AS v(x)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
