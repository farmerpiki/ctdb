#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT ARRAY[ARRAY[1]]",ctdb::sql::catalog<T>> rejected;
