#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"DELETE FROM t USING u WHERE t.id=u.id RETURNING missing.*",ctdb::sql::catalog<T,U>> invalid;
