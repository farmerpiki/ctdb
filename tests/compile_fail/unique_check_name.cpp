#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER CONSTRAINT repeated UNIQUE,CONSTRAINT repeated CHECK(n>0))">;
T::row_type invalid;
