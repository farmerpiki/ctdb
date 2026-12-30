export module inventory.queries;
import std;
export import inventory.model;

export namespace inventory_app {
using Available=ctdb::sql::query<
    "WITH available AS (SELECT id,label,stock FROM products WHERE stock >= $1) SELECT id,label FROM available",Schema>;
using Add=ctdb::sql::statement<
    "INSERT INTO products VALUES ($1,$2,$3) RETURNING id,label",Schema>;
using Projection=Available::result_type;
struct has_stock {
    constexpr bool operator()(Definition::row_type const& row) const {return row.stock>0;}
};
inline constexpr auto stocked_rows=ctdb::execution::filter(has_stock{}) | ctdb::execution::take(8);
bool matches(Projection const& row);
unsigned count_available(Database const& db);
}
