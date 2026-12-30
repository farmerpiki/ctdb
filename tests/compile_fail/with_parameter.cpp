#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<R"sql(WITH q AS (SELECT $1::integer) SELECT $1::bigint)sql",C> invalid;
