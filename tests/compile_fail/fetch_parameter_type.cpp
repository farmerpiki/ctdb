#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT id FROM t WHERE n=$1 ORDER BY id FETCH FIRST $1 ROWS ONLY",ctdb::sql::catalog<T>>::result_type invalid;
