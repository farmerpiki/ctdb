#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<R"SQL(SELECT to_char(0,'B999'))SQL",ctdb::sql::catalog<T>> invalid;
