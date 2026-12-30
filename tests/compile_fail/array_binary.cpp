#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT ARRAY['x'::bytea]",ctdb::sql::catalog<T>> rejected;
