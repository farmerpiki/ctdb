#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<R"SQL(SELECT * FROM generate_series(1::numeric,2::numeric))SQL",ctdb::sql::catalog<T>> invalid;
