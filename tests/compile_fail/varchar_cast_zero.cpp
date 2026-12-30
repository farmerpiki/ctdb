#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT 'abc'::varchar(0)",ctdb::sql::catalog<T>> invalid;
