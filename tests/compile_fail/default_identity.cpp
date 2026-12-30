#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id SERIAL PRIMARY KEY DEFAULT 1)",4>;
T::row_type invalid;
