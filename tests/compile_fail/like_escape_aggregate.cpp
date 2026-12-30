#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id FROM customers WHERE email LIKE '%' ESCAPE MIN(email)",sql_example::Schema> invalid;
