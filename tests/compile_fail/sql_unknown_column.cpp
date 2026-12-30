#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT missing FROM customers)SQL", sql_example::Schema> invalid;
