#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<R"SQL(SELECT trunc('08:00:2b:01:02:03'::MACADDR,1))SQL",ctdb::sql::catalog<T>> invalid;
