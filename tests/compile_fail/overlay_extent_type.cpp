#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>;
ctdb::sql::query<"SELECT overlay('abc' placing 'x' from 1 for TRUE)",C> invalid;
