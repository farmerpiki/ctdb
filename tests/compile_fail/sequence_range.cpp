#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE items (id SMALLINT GENERATED ALWAYS AS IDENTITY (START 32768) PRIMARY KEY)">;
T::row_type invalid;
