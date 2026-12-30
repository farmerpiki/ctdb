#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, stamp TEXT GENERATED ALWAYS AS IDENTITY)">;
T::row_type invalid;
