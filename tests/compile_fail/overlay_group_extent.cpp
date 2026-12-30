#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,n INTEGER)">>;
ctdb::sql::query<"SELECT overlay(min(v) placing 'x' from 1 for n) FROM t GROUP BY id",C> invalid;
