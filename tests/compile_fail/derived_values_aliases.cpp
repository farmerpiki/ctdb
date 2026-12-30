#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT * FROM (VALUES(1)) AS v(x,y)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
