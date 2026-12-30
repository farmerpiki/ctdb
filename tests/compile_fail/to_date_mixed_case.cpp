#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<"SELECT to_date('20100309','YyYyMMDD')",ctdb::sql::catalog<T>> rejected;
