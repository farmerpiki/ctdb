#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,class INTEGER)">;
ctdb::sql::statement<"SELECT id+1 AS x,class+1 AS x FROM t GROUP BY x",ctdb::sql::catalog<T>> invalid;
