#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers WHERE email LIKE 'abc!' ESCAPE '!')SQL",sql_example::Schema> invalid;
