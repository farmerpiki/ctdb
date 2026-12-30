#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT CASE id WHEN true THEN 1 ELSE 2 END AS v FROM t",ctdb::sql::catalog<T>> invalid;
