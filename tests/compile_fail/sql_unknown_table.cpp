#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM missing)SQL", sql_example::Schema> invalid;
