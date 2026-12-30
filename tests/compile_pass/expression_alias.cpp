#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,b BOOLEAN,s TEXT)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT COALESCE(n,0) FROM t",C> invalid;
