#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<R"SQL(SELECT to_char(42,'RN!'))SQL",ctdb::sql::catalog<T>> invalid;
