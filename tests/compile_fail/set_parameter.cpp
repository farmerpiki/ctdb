#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT $1::integer UNION SELECT $1::bigint",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
