#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,c CHAR(4))",64>;
ctdb::sql::query<R"SQL(SELECT v AS label FROM t ORDER BY label COLLATE "C")SQL",ctdb::sql::catalog<T>>::result_type invalid;
