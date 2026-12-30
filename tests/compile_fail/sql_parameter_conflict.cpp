#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE email = $1 AND credit_cents = $1)SQL", sql_example::Schema> invalid;
