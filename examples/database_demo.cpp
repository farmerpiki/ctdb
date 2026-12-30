#ifndef CTDB_USE_MODULES
#include <print>
#include <array>
#endif
#include <ctdb/api.hpp>

using Customers = ctdb::sql::create_table<R"SQL(
    CREATE TABLE customers (id BIGINT PRIMARY KEY, email TEXT NOT NULL)
)SQL", 64>;
using Orders = ctdb::sql::create_table<R"SQL(
    CREATE TABLE orders (id BIGINT PRIMARY KEY,
        customer_id BIGINT NOT NULL REFERENCES customers(id), total_cents INTEGER NOT NULL)
)SQL">;
using Schema = ctdb::sql::catalog<Customers, Orders>;
using Page = ctdb::sql::query<R"SQL(
    SELECT o.id AS order_id, c.email, o.total_cents
    FROM orders o JOIN customers c ON o.customer_id = c.id
    WHERE NOT (o.total_cents < $1) OR o.id = 102
    ORDER BY total_cents DESC, order_id LIMIT $2 OFFSET $3
)SQL", Schema>;
using Totals = ctdb::sql::query<
    "SELECT COUNT(*) AS n, SUM(total_cents) AS total FROM orders", Schema>;

int main() {
    ctdb::database<Schema, 16, 32> db;
    if (!db.insert<"customers">({1, "ana@example.com"}) ||
        !db.insert<"customers">({2, "ben@example.com"}) ||
        !db.insert<"orders">({101, 1, 12000}) ||
        !db.insert<"orders">({102, 2, 3000}) ||
        !db.replace<"orders">(102, {102, 2, 4000})) return 1;
    std::array<Page::workspace_type, 32> workspace{};
    auto page = Page{}.execute(db.view(), {.p1 = 10000, .p2 = 10, .p3 = 0},
        [](auto const& row) {
            std::print("order={} email={} cents={}\n", row.order_id,row.email,row.total_cents);
        }, workspace);
    if (!page) return 2;
    if (!Totals{}.execute(db.view(), [](auto const& row) {
        std::print("orders={} total={}\n", row.n,row.total.value_or(0));
    })) return 3;
    auto blocked = db.erase<"customers">(1);
    if (blocked || blocked.error() != ctdb::error::referenced_row) return 4;
    std::print("Parent deletion rejected while its order exists.\n");
    if (!db.erase<"orders">(101) || !db.erase<"customers">(1)) return 5;
}
