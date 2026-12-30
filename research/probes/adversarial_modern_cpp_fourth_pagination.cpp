#include <ctdb/sql.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n BIGINT,flag BOOLEAN)">;
using C=ctdb::sql::catalog<T>;
using Q=ctdb::sql::query<"SELECT id FROM t LIMIT $1",C>;
static_assert(sizeof(Q::parameters));
static_assert(std::meta::nonstatic_data_members_of(^^Q::parameters,std::meta::access_context::current()).size()==1);
using R=ctdb::sql::query<"SELECT id FROM t WHERE flag=$2 LIMIT $1",C>;
static_assert(sizeof(R::parameters));
