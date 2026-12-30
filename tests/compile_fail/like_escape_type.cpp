#include "sql_schema.hpp"
ctdb::sql::query<"SELECT email LIKE '%' ESCAPE id FROM customers",sql_example::Schema> invalid;
