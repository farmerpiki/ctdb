#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,s SMALLINT)">;
ctdb::sql::query<"SELECT gcd(s,s) AS v FROM t",ctdb::sql::catalog<T>>::result_type invalid;
