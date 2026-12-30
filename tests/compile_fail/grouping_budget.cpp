#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER)",8>;
using Q=ctdb::sql::query<"SELECT count(*) FROM t GROUP BY CUBE(a,b,id,1+0,2+0,3+0,4+0,5+0,6+0)",ctdb::sql::catalog<T>>;
Q q;
