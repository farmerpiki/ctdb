#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>;
ctdb::sql::query<"SELECT replace('abc',1,'x')",C> invalid;
