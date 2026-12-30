#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(a INTEGER)">;
ctdb::sql::statement<"UPDATE t SET a=1",ctdb::sql::catalog<T>> rejected;
