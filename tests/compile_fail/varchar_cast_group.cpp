#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v VARCHAR(4))">;
ctdb::sql::query<"SELECT v::varchar(2),COUNT(*) FROM t GROUP BY v::varchar(1)",ctdb::sql::catalog<T>> invalid;
