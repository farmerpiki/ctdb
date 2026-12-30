#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T,U>;
ctdb::sql::query<"SELECT id FROM t CROSS JOIN u",C> invalid;
