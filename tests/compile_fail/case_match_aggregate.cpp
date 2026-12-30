#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT SUM(CASE id WHEN SUM(id) THEN 1 ELSE 0 END) AS v FROM t",ctdb::sql::catalog<T>> invalid;
