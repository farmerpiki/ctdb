#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers; DROP TABLE customers)SQL", sql_example::Schema> invalid;
