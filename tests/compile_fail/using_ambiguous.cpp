#include <ctdb/api.hpp>
using L=ctdb::sql::create_table<"CREATE TABLE l(id INTEGER PRIMARY KEY,n INTEGER)">;
using R=ctdb::sql::create_table<"CREATE TABLE r(id INTEGER PRIMARY KEY,n INTEGER)">;
ctdb::sql::query<"SELECT n FROM l JOIN r USING(id)",ctdb::sql::catalog<L,R>>::result_type invalid;
