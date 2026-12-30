#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<"SELECT SUM(credit_cents) FROM customers", sql_example::Schema> supported;
