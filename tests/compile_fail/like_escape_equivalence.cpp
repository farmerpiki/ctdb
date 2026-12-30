#include "sql_schema.hpp"
ctdb::sql::query<"SELECT email LIKE '%' ESCAPE LEFT(email,1),COUNT(*) FROM customers GROUP BY email LIKE '%' ESCAPE RIGHT(email,1)",sql_example::Schema> invalid;
