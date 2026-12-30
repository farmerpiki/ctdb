#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<"SELECT COUNT(*) AS n FROM customers GROUP BY credit_cents", sql_example::Schema> supported;
