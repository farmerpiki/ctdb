#include "sql_schema.hpp"
ctdb::sql::query<"SELECT email FROM customers ORDER BY email", sql_example::Schema> supported;
