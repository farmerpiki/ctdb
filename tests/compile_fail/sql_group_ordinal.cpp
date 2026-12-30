#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id FROM customers GROUP BY 2", sql_example::Schema> invalid;
