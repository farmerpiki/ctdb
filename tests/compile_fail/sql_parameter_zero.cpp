#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE id = $0)SQL", sql_example::Schema> invalid;
