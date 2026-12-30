#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(uid INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT * FROM t a, (t b JOIN u ON a.n=u.n) j",ctdb::sql::catalog<T,U>> invalid;
