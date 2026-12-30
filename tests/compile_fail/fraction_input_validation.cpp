#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<R"SQL(SELECT pg_input_is_valid('1.5','numeric'))SQL",ctdb::sql::catalog<T>> invalid;
