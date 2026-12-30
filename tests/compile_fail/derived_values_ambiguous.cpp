#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT x FROM (VALUES(1,2)) AS v(x,x)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
