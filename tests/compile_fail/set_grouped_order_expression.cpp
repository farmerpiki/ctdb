#include <ctdb/api.hpp>
ctdb::sql::query<"(SELECT 1 AS x UNION SELECT 2) ORDER BY x+1",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
