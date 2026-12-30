#ifndef CTDB_USE_MODULES
#include <print>
#endif
#include <ctdb/api.hpp>
#include "schema.hpp"

int main() {
    ctdb::table<Customer, 8> customers;
    ctdb::table<Order, 16> orders;
    if (!customers.insert({1, "ana@example.com", 25'000}) ||
        !customers.insert({2, "ben@example.com", 5'000}) ||
        !orders.insert({101, 1, 12'000}) || !orders.insert({102, 2, 3'000})) return 1;

    std::print("Reflected filter/projection: credit >= 10000\n");
    customers_with_credit.for_each(customers, 10'000, [](auto const& row) {
        std::print("  {} {}\n", row.id,row.email);
    });
    std::print("Compiled indexed inner join: orders -> customers\n");
    orders_by_customer.for_each(orders, customers, [](Order order, Customer customer) {
        std::print("  order={} customer={} total={}\n", order.id,customer.email,order.total_cents);
    });
    if (!customers.replace(1, {1, "ana+updated@example.com", 30'000})) return 1;
    std::print("Reserved inline storage: customers={} bytes, orders={} bytes\n", sizeof(customers),sizeof(orders));
}
