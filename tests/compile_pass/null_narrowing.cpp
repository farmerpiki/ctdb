#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v INTEGER)">;
ctdb::sql::statement<"INSERT INTO t(id) SELECT v FROM t",ctdb::sql::catalog<T>> supported;
