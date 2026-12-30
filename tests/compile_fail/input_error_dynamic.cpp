#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT)">;
ctdb::sql::query<"SELECT * FROM pg_input_error_info($1,'bool')",ctdb::sql::catalog<T>> rejected;
