#include "sql_schema.hpp"
ctdb::sql::query<"SELECT COUNT(*) FILTER(WHERE COUNT(*)>0) AS n FROM customers", sql_example::Schema> invalid;
