#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id FROM customers HAVING COUNT(*)>1", sql_example::Schema> invalid;
