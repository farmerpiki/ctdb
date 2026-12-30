#include "sql_schema.hpp"
ctdb::sql::query<"SELECT BOOL_AND(credit_cents) FROM customers", sql_example::Schema> invalid;
