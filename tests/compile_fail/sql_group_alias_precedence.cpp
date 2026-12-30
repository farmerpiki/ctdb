#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id AS credit_cents,COUNT(*) AS n FROM customers GROUP BY credit_cents", sql_example::Schema> invalid;
