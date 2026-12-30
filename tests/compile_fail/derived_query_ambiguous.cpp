#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT x FROM (SELECT 1 AS a,2 AS b) s(x,x)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
