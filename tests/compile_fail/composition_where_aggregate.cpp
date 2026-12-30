#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT id FROM t WHERE SUM(n)>0",C> invalid;
