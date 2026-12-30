#include <ctdb/api.hpp>
using Fixture=ctdb::sql::create_table<"CREATE TABLE fixture (id INTEGER PRIMARY KEY)">;
using Schema=ctdb::sql::catalog<Fixture>;
// Unchanged PostgreSQL text.sql line 26: there is no numeric-only || operator.
ctdb::sql::query<"select 3 || 4.0;",Schema> invalid;
