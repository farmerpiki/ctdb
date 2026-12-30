#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT * FROM (t a JOIN t b USING(id)) AS x",ctdb::sql::catalog<T>> valid;
