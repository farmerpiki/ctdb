#include <ctdb/api.hpp>
ctdb::sql::query<R"sql(SELECT 'abc'::bytea COLLATE "C" = 'abc'::bytea)sql",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
