#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT t.id FROM t JOIN (SELECT t.id AS x) s ON true",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
