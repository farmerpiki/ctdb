#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT a.id FROM t a,t b,t c,t d,t e,t f,t g,t h,t i",ctdb::sql::catalog<T>> invalid;
