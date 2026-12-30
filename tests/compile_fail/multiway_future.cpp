#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT a.id FROM t a JOIN t b ON a.id=c.id JOIN t c ON b.id=c.id",ctdb::sql::catalog<T>> invalid;
