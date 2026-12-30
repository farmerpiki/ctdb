#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>;
using Q=ctdb::sql::query<"SELECT 'abcdefg' SIMILAR TO '_bcd#%' ESCAPE '##' AS error",C>;
static_assert(sizeof(Q::result_type));
