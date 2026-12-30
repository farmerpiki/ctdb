#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT * FROM t a JOIN t b USING(id) JOIN t c USING(missing)",ctdb::sql::catalog<T>> invalid;
