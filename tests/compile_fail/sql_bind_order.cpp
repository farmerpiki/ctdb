#include "sql_schema.hpp"
ctdb::table<sql_example::Customers::row_type, 4> customers;
ctdb::table<sql_example::Orders::row_type, 4> orders;
auto invalid = ctdb::sql::bind<sql_example::Schema>(orders, customers);
