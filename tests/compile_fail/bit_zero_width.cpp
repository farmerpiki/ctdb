#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(b BIT(0))">;
T rejected;
