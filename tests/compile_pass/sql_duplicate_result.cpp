#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<R"SQL(SELECT c.id, o.id FROM orders o JOIN customers c ON o.customer_id = c.id)SQL", sql_example::Schema> invalid;
