#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE credit_cents = $2)SQL", sql_example::Schema> invalid;
