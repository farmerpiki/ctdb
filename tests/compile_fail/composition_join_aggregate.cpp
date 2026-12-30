#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT a.id FROM t a JOIN t b ON SUM(a.n)=b.n",C> invalid;
