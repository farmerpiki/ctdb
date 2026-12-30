#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE date_tbl(f1 DATE)">;
ctdb::sql::query<"SELECT EXTRACT(SECOND FROM DATE '2020-08-11')",ctdb::sql::catalog<T>> invalid;
