#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT starts_with(n,'x') AS v FROM t",ctdb::sql::catalog<T>> invalid;
