#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, flag BOOLEAN NOT NULL DEFAULT 1)",4>;
T::row_type invalid;
