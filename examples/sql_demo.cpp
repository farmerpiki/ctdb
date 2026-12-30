#ifndef CTDB_USE_MODULES
#include <print>
#endif
#include <ctdb/api.hpp>
#include "sql_schema.hpp"

int main() {
    using namespace sql_example;
    ctdb::table<Customers::row_type, 8> customers;
    ctdb::table<Orders::row_type, 16> orders;
    if (!customers.insert({1, "ana@example.com", 25'000}) ||
        !customers.insert({2, "ben@example.com", 5'000}) ||
        !orders.insert({101, 1, 12'000}) || !orders.insert({102, 2, 3'000})) return 1;
    auto db = ctdb::sql::bind<Schema>(customers, orders);
    std::print("SQL-generated filter/projection: credit >= 10000\n");
    customers_with_credit.for_each(db, {.p1 = 10'000}, [](auto const& row) {
        std::print("  {} {}\n", row.id,row.email);
    });
    static_assert(decltype(orders_by_customer)::uses_primary_key_join);
    std::print("SQL-generated indexed inner join: orders -> customers\n");
    orders_by_customer.for_each(db, [](auto const& row) {
        std::print("  order={} customer={} total={}\n", row.order_id,row.email,row.total_cents);
    });
    if (!customers.replace(1, {1, "ana+updated@example.com", 30'000})) return 1;
    std::print("Reserved inline storage: customers={} bytes, orders={} bytes\n", sizeof(customers),sizeof(orders));
}
