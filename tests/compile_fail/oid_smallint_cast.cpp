#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
ctdb::sql::query<R"SQL(SELECT '4294967295'::OID::SMALLINT)SQL",ctdb::sql::catalog<T>> invalid;
