#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT a.id FROM t a JOIN t b ON coalesce(a.id,c.id)=b.id JOIN t c ON true",ctdb::sql::catalog<T>> invalid;
