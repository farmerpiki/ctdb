#include <ctdb/sql.hpp>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
struct undeclared_adapter:ctdb::sql::query<"SELECT id FROM t",C> {
    static constexpr auto node_kind=ctdb::sql::query_node_kind::derived;
};
// A new composition node must make its access barrier/transparency explicit.
template struct ctdb::sql::detail::projected_columns<undeclared_adapter,C,ctdb::sql::detail::derived_source{}>;
