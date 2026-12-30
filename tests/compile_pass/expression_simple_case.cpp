#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,b BOOLEAN,s TEXT)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT CASE n WHEN 1 THEN 2 END AS result FROM t",C> supported;
