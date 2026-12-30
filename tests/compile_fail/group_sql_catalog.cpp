#include <ctdb/api.hpp>
struct Row { [[= ctdb::primary_key{}]] std::int64_t id; };
using A=ctdb::sql::relation<"a",Row>;
using B=ctdb::sql::relation<"b",Row>;
using DB=ctdb::transactional_database<ctdb::sql::catalog<A,B>,4096,8,8>;
using S=ctdb::sql::statement<"WITH inserted AS (INSERT INTO a (id) VALUES (1) RETURNING *) SELECT * FROM b",ctdb::sql::catalog<B,A>>;
ctdb::group_commit<DB>::sql_request<S,8> invalid({});
