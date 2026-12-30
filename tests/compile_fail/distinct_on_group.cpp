#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,n INTEGER,tag TEXT)">;
ctdb::sql::query<R"SQL(SELECT DISTINCT ON(n) g FROM t GROUP BY g)SQL",ctdb::sql::catalog<T>>::result_type invalid;
