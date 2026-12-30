#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"UPDATE t SET n=u.n FROM u WHERE t.id=u.id RETURNING u.n",ctdb::sql::catalog<T,U>> invalid;
