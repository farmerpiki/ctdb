#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<R"SQL(SELECT macaddr8_set7bit('08:00:2b:01:02:03'::MACADDR))SQL",ctdb::sql::catalog<T>> invalid;
