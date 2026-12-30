#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY DEFAULT 1 DEFAULT 2)",4>;
T::row_type invalid;
