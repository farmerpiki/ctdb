#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers ORDER BY id COLLATE "C")SQL",sql_example::Schema> invalid;
