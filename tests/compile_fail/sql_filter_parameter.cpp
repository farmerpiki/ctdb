#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id BIGINT PRIMARY KEY,amount INTEGER NOT NULL)">;
using S=ctdb::sql::catalog<T>;
ctdb::sql::query<"SELECT COUNT(*) FILTER(WHERE amount>$1) AS n FROM t HAVING COUNT(*) FILTER(WHERE amount>$1)>$1",S> invalid;
