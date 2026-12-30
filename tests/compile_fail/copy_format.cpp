#include <ctdb/api.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER)">;using S=ctdb::sql::copy_from<"COPY t FROM stdin WITH CSV;\n1\n\\.\n",ctdb::sql::catalog<T>>;S rejected;
