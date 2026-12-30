#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY)">;
ctdb::sql::statement<"DELETE FROM t USING u WHERE t.id=u.id RETURNING CASE WHEN id=1 THEN t.id ELSE 0 END AS v",ctdb::sql::catalog<T,U>> invalid;
