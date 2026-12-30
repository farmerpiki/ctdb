#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,c CHAR(4))",64>;
ctdb::sql::query<R"SQL(SELECT GREATEST(v,1) AS v FROM t)SQL",ctdb::sql::catalog<T>>::result_type invalid;
