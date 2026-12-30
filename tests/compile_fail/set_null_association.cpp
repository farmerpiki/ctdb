#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT NULL UNION SELECT NULL UNION SELECT 1",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
