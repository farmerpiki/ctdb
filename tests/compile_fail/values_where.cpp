#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"VALUES(1) WHERE TRUE",ctdb::sql::catalog<T>> invalid;
