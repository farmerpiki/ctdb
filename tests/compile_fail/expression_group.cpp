#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,b BOOLEAN,s TEXT)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT id,COALESCE(n,0) AS result FROM t GROUP BY id",C> invalid;
