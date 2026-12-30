#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT * FROM (SELECT 1 AS x) s(a,b)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
