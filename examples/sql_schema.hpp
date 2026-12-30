#pragma once
#include <ctdb/api.hpp>

namespace sql_example {
using Customers = ctdb::sql::create_table<R"SQL(
    CREATE TABLE customers (
        id BIGINT PRIMARY KEY,
        email TEXT NOT NULL,
        credit_cents BIGINT NOT NULL
    )
)SQL", 64>;
using Orders = ctdb::sql::create_table<R"SQL(
    CREATE TABLE orders (
        id BIGINT PRIMARY KEY,
        customer_id BIGINT NOT NULL,
        total_cents BIGINT NOT NULL
    )
)SQL">;
using Schema = ctdb::sql::catalog<Customers, Orders>;
inline constexpr ctdb::sql::query<R"SQL(
    SELECT id, email FROM customers WHERE credit_cents >= $1
)SQL", Schema> customers_with_credit;
inline constexpr ctdb::sql::query<R"SQL(
    SELECT o.id AS order_id, c.email, o.total_cents
    FROM orders AS o
    INNER JOIN customers AS c ON o.customer_id = c.id
)SQL", Schema> orders_by_customer;
} // namespace sql_example
