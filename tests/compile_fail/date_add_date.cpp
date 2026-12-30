#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE date_tbl(f1 DATE)">;
ctdb::sql::query<"SELECT DATE '2000-01-01' + DATE '2000-01-02'",ctdb::sql::catalog<T>> invalid;
