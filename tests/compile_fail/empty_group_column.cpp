#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT id FROM t GROUP BY ()",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
