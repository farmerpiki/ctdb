#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE email LIKE '%' ESCAPE 'xx')SQL",sql_example::Schema> invalid;
