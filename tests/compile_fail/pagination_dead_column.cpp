#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT id FROM t LIMIT CASE WHEN TRUE THEN 1 ELSE id END",ctdb::sql::catalog<T>> invalid;
