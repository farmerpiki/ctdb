#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM "CUSTOMERS")SQL", sql_example::Schema> invalid;
