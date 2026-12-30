#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id BIGINT PRIMARY KEY)">;
ctdb::sql::query<"SELECT ABS('text') AS v FROM t",ctdb::sql::catalog<T>> invalid;
