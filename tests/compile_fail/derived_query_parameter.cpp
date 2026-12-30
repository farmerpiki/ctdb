#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT $1::text FROM (SELECT $1::integer AS x) s",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
