#include <ctdb/api.hpp>
using L=ctdb::sql::create_table<"CREATE TABLE l(id INTEGER PRIMARY KEY,n INTEGER)">;
using R=ctdb::sql::create_table<"CREATE TABLE r(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT id FROM l JOIN r USING(missing)",ctdb::sql::catalog<L,R>>::result_type invalid;
