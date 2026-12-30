#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT x,count(*) FROM (VALUES(1)) AS v(x)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
