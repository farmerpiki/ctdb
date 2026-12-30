#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v INTEGER)">;
ctdb::sql::query<"SELECT COUNT(*) AS n FROM t HAVING COUNT(v)>0",ctdb::sql::catalog<T>> supported;
