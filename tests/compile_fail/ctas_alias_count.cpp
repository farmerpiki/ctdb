#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE source(id INTEGER PRIMARY KEY,v VARCHAR(8))">;
ctdb::sql::create_table_as<"CREATE TABLE copied(a,b) AS SELECT id FROM source",ctdb::sql::catalog<T>>::row_type rejected;
