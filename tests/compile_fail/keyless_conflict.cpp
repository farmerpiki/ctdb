#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(a INTEGER)">;
ctdb::sql::statement<"INSERT INTO t VALUES(1) ON CONFLICT DO NOTHING",ctdb::sql::catalog<T>> rejected;
