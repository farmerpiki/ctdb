#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE id = $18446744073709551616)SQL", sql_example::Schema> invalid;
