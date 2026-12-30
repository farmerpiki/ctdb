#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(a INTEGER)">;
ctdb::sql::statement<"DELETE FROM t",ctdb::sql::catalog<T>> rejected;
