#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT to_date('March 9, 2010','Month DD, YYYY')",ctdb::sql::catalog<T>> rejected;
