#include <ctdb/sql.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T>;
#ifdef REVERSED
using Q=ctdb::sql::query<"SELECT id FROM t WHERE 2147483648 > n",C>;
#else
using Q=ctdb::sql::query<"SELECT id FROM t WHERE n < 2147483648",C>;
#endif
Q q;
