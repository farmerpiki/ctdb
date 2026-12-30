#include "sql_schema.hpp"
ctdb::sql::query<"SELECT BIT_XOR(email) FROM customers", sql_example::Schema> invalid;
