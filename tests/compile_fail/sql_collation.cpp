#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT email FROM customers ORDER BY email COLLATE "en_US")SQL",sql_example::Schema> invalid;
