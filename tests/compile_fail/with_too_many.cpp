#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
ctdb::sql::query<R"sql(WITH q0 AS (SELECT 0), q1 AS (SELECT 1), q2 AS (SELECT 2), q3 AS (SELECT 3), q4 AS (SELECT 4), q5 AS (SELECT 5), q6 AS (SELECT 6), q7 AS (SELECT 7), q8 AS (SELECT 8) SELECT 1)sql",C> invalid;
