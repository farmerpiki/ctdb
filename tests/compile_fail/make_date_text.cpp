#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE date_tbl(f1 DATE)">;
ctdb::sql::query<"SELECT make_date('2000',1,1)",ctdb::sql::catalog<T>> invalid;
