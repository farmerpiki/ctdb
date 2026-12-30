#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER)">;
ctdb::sql::query<"SELECT DISTINCT ON(g) g AS a,g AS b FROM t ORDER BY 2",ctdb::sql::catalog<T>>::result_type invalid;
