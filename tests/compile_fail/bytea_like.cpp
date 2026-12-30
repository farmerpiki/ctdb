#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT 'abc'::bytea LIKE 'a%'",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
