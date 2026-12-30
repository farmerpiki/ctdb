#include <ctdb/api.hpp>
using C=ctdb::sql::catalog<>;
ctdb::sql::query<"SELECT div(1::FLOAT8,2)",C> invalid;
