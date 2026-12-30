#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"UPDATE t SET (id,n)=(1,2)",ctdb::sql::catalog<T,U>> invalid;
