#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,CONSTRAINT repeated CHECK(n>0), CONSTRAINT repeated CHECK(n<5))">;
ctdb::sql::catalog<T> invalid;
