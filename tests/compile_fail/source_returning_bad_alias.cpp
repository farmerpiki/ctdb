#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"UPDATE t SET n=s.n FROM u s WHERE t.id=s.id RETURNING u.n",ctdb::sql::catalog<T,U>> invalid;
