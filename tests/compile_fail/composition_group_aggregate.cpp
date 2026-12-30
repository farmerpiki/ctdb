#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT COALESCE(SUM(n),0) AS total FROM t GROUP BY total",C> invalid;
