#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v INTEGER NOT NULL)">;
ctdb::sql::statement<"INSERT INTO t VALUES(1,NULL)",ctdb::sql::catalog<T>> supported;
