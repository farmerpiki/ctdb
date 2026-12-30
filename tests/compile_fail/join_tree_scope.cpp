#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT a.id FROM t a JOIN (t b JOIN t c ON a.id=c.id) ON a.id=b.id",ctdb::sql::catalog<T>> invalid;
