#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(c CHAR PRIMARY KEY)">;
T::row_type invalid;
