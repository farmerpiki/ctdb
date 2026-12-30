#include "sql_schema.hpp"
ctdb::sql::query<"SELECT COUNT(*) AS n FROM customers HAVING COUNT(*) IS TRUE", sql_example::Schema> invalid;
