#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT ('a',1)<('b',2) AS v",ctdb::sql::catalog<T>> supported;
