#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(uid INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT j.n FROM ((t JOIN u USING(n)) j) k",ctdb::sql::catalog<T,U>> invalid;
