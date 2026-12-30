#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT width_bucket(1,0,10,5::BIGINT)",ctdb::sql::catalog<T>> invalid;
