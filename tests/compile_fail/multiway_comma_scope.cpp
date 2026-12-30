#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT a.id FROM t a,t b JOIN t c ON a.id=c.id",ctdb::sql::catalog<T>> invalid;
