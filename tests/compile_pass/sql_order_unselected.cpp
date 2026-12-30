#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id FROM customers ORDER BY credit_cents", sql_example::Schema> supported;
