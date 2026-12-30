#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT)">;
ctdb::sql::query<"SELECT pg_input_is_valid(id,'bool') FROM t",ctdb::sql::catalog<T>> rejected;
