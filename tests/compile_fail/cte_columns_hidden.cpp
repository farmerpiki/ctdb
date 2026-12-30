#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"WITH c(k) AS(SELECT id FROM t) SELECT id FROM c",ctdb::sql::catalog<T>> invalid;
