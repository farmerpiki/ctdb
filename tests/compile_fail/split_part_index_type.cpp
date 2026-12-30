#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n BIGINT)">;
ctdb::sql::query<"SELECT split_part('a:b',':',n) AS v FROM t",ctdb::sql::catalog<T>>::result_type invalid;
