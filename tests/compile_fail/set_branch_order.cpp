#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT 1 ORDER BY 1 UNION SELECT 2",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
