#include "sql_schema.hpp"
ctdb::sql::query<"SELECT DISTINCT ON (id) id FROM customers ORDER BY credit_cents,id", sql_example::Schema> invalid;
