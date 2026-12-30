#include <ctdb/api.hpp>
ctdb::sql::query<"SELECT hmac('abc','key','sha3-256')",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
