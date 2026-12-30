#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"VALUES(DEFAULT)",ctdb::sql::catalog<T>> invalid;
