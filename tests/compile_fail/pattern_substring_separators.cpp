#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>;
using Q=ctdb::sql::query<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a*#"%#"g*#"x' ESCAPE '#') AS "error";)sql",C>;
static_assert(sizeof(Q));
