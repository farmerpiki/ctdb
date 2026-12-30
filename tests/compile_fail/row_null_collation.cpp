#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT ROW(1 COLLATE \"C\") IS NULL AS v",ctdb::sql::catalog<T>> invalid;
