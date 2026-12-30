#include <ctdb/api.hpp>
ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v VARCHAR GENERATED ALWAYS AS IDENTITY)"> invalid;
