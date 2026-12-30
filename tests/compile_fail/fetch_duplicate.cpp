#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT id FROM t LIMIT 2 FETCH FIRST ROW ONLY",ctdb::sql::catalog<T>>::result_type invalid;
