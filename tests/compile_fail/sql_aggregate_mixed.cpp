#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id, COUNT(*) FROM customers", sql_example::Schema> invalid;
