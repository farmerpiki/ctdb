#include "sql_schema.hpp"
ctdb::sql::query<"SELECT id FROM customers WHERE credit_cents IS TRUE", sql_example::Schema> invalid;
