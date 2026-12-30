#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER UNIQUE DEFERRABLE)">;
T::row_type invalid;
