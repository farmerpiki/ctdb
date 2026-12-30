#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE email LIKE email)SQL",sql_example::Schema> supported;
