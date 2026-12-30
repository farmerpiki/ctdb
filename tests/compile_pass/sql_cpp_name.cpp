#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id AS "not-a-cpp-name" FROM customers)SQL", sql_example::Schema> invalid;
