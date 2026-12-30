#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT x,count(*) FROM (SELECT 1 AS x) s",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
