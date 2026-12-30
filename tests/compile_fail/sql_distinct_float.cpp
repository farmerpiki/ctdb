#include <ctdb/api.hpp>
struct Row { [[=ctdb::primary_key{}]] std::int64_t id; double value; };
using Schema=ctdb::sql::catalog<ctdb::sql::relation<"t",Row>>;
ctdb::sql::query<"SELECT DISTINCT value FROM t",Schema> invalid;
