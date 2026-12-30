#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id FROM customers LIMIT 1 LIMIT 2", sql_example::Schema> invalid;
