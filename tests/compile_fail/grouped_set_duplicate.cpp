#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::statement<"UPDATE t SET (n,tag)=(1,'x'),n=2",ctdb::sql::catalog<T,U>> invalid;
