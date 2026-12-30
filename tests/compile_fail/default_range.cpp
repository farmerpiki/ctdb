#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount SMALLINT NOT NULL DEFAULT 32768)",4>;
T::row_type invalid;
