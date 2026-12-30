#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY DEFAULT now())",4>;
T::row_type invalid;
