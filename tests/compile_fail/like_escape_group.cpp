#include "sql_schema.hpp"
ctdb::sql::query<"SELECT COUNT(*), 'abc' LIKE '%' ESCAPE email FROM customers",sql_example::Schema> invalid;
