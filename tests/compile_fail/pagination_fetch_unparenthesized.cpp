#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT id FROM t FETCH FIRST 1+1 ROWS ONLY",ctdb::sql::catalog<T>> invalid;
