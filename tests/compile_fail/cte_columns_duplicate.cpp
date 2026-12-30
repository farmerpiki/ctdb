#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"WITH c(n) AS(SELECT id,n FROM t) SELECT n FROM c",ctdb::sql::catalog<T>> invalid;
