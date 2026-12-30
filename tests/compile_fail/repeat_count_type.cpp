#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>;
ctdb::sql::query<"SELECT repeat('abc',1::BIGINT)",C> invalid;
