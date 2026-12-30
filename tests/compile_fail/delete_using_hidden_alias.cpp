#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T,U>;
ctdb::sql::statement<"DELETE FROM t AS target USING u WHERE t.id=u.id",C> invalid;
