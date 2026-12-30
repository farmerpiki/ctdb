#include <ctdb/api.hpp>
ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,b BYTEA DEFAULT 'a')">::row_type invalid;
