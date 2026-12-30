#include "sql_schema.hpp"
ctdb::sql::query<"SELECT BOOL_OR(*) FROM customers", sql_example::Schema> invalid;
