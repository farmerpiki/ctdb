#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT)">;
ctdb::sql::query<R"SQL(SELECT CAST('a' AS CHAR(0)))SQL",ctdb::sql::catalog<T>> invalid;
