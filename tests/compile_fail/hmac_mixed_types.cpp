#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT hmac('abc'::text,'key'::bytea,'sha256')",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
