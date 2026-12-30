#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,class INTEGER)">;
ctdb::sql::statement<"WITH c AS(SELECT 1,2) SELECT \"?column?\" FROM c",ctdb::sql::catalog<T>> invalid;
