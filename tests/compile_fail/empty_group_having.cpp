#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT 1 FROM t GROUP BY () HAVING id>0",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
