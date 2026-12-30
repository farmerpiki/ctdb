#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id FROM customers WHERE id IN ()", sql_example::Schema> invalid;
