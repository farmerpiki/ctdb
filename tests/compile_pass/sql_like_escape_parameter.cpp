#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE email LIKE $1 ESCAPE $2)SQL",sql_example::Schema> valid;
