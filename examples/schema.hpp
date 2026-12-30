#pragma once
#ifndef CTDB_USE_MODULES
#include <cstdint>
#include <string_view>
#endif
#include <ctdb/api.hpp>

struct Customer {
    [[= ctdb::primary_key{}]] std::uint64_t id;
    [[= ctdb::max_bytes{64}]] std::string_view email;
    std::int64_t credit_cents;
};
struct Order {
    [[= ctdb::primary_key{}]] std::uint64_t id;
    std::uint64_t customer_id;
    std::int64_t total_cents;
};
inline constexpr ctdb::select_ge<Customer, ^^Customer::credit_cents,
    ^^Customer::id, ^^Customer::email> customers_with_credit;
inline constexpr ctdb::indexed_join<^^Order::customer_id, ^^Customer::id> orders_by_customer;
