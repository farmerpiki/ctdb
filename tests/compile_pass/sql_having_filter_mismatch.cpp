#include <ctdb/api.hpp>
#include "sql_schema.hpp"
ctdb::sql::query<"SELECT COUNT(*) FILTER(WHERE id=1) AS n FROM customers HAVING COUNT(*) FILTER(WHERE id=2)>0", sql_example::Schema> supported;
