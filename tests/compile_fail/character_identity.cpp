#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,c CHAR GENERATED ALWAYS AS IDENTITY)">;
T::row_type invalid;
