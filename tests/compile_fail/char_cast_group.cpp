#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT)">;
ctdb::sql::query<R"SQL(SELECT v::CHAR(2) FROM t GROUP BY v::CHAR(3))SQL",ctdb::sql::catalog<T>> invalid;
