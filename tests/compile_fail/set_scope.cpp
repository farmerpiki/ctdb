#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT 1 AS a UNION SELECT a",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
