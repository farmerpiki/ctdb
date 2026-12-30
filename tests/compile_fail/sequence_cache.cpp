#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER GENERATED ALWAYS AS IDENTITY (CACHE 0) PRIMARY KEY)">;
T::row_type invalid;
