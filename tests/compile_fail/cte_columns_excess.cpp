#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"WITH c(a,b) AS(SELECT id FROM t) SELECT a FROM c",ctdb::sql::catalog<T>> invalid;
