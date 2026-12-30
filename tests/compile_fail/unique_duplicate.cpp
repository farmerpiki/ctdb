#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER CONSTRAINT repeated UNIQUE,CONSTRAINT repeated UNIQUE(id,n))">;
T::row_type invalid;
