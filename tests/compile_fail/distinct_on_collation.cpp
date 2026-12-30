#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,n INTEGER,tag TEXT)">;
ctdb::sql::query<R"SQL(SELECT DISTINCT ON(tag) id FROM t ORDER BY tag COLLATE "C",id)SQL",ctdb::sql::catalog<T>>::result_type invalid;
