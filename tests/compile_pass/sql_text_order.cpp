#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE email > 'a')SQL", sql_example::Schema> supported;
