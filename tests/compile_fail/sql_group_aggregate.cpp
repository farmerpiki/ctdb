#include "sql_schema.hpp"
ctdb::sql::query<"SELECT COUNT(*) AS n FROM customers GROUP BY 1", sql_example::Schema> invalid;
