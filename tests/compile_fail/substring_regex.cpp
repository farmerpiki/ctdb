#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT)">;
ctdb::sql::query<"SELECT substring(v FROM v) AS v FROM t",ctdb::sql::catalog<T>>::result_type invalid;
