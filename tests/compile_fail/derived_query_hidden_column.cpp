#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT id FROM (SELECT 1 AS x FROM t) s",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
