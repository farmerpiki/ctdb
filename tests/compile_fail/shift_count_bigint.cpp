#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT id << 1::bigint AS v FROM t",ctdb::sql::catalog<T>>::result_type invalid;
