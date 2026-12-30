#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT id FROM customers GROUP BY id WINDOW w AS ())SQL", sql_example::Schema> invalid;
