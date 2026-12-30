#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,CHECK(missing>0))">;
ctdb::sql::catalog<T> invalid;
