#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT hmac($1,'key','sha256')",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
