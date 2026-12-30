#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,CHECK(n) NOT ENFORCED)">;
ctdb::sql::catalog<T> invalid;
