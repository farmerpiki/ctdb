#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT trunc(1.5,2::BIGINT)",ctdb::sql::catalog<T>> invalid;
