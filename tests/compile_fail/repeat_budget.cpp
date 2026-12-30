#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT repeat('ab',1048576)",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
