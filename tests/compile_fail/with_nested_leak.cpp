#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<R"sql(WITH q AS (WITH hidden AS (SELECT 1) TABLE hidden) TABLE hidden)sql",C> invalid;
