#include <ctdb/api.hpp>
ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v INTEGER NULL NOT NULL)"> invalid;
