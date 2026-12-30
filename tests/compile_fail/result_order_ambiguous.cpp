#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,class INTEGER)">;
ctdb::sql::statement<"SELECT id AS x,class AS x FROM t ORDER BY x",ctdb::sql::catalog<T>> invalid;
