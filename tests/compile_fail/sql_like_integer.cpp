#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE id LIKE '1%')SQL",sql_example::Schema> invalid;
