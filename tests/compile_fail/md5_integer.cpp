#include <ctdb/api.hpp>
ctdb::sql::query<R"sql(SELECT md5(123))sql",ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">>> invalid;
