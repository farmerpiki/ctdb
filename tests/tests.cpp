#ifndef CTDB_USE_MODULES
#include <print>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string_view>
#include <type_traits>
#endif
#include <ctdb/api.hpp>
#include "schema.hpp"
#include "allocation_probe.hpp"

namespace {
unsigned failures = 0;
void check(bool value, char const* expression, int line) {
    if (!value) {
        ++failures;
        // Failure diagnostics are deliberately outside the allocation guarantee.
        bool previous = allocation_probe::enabled;
        allocation_probe::enabled = false;
        std::print(stderr, "line {}: {}\n", line,expression);
        allocation_probe::enabled = previous;
    }
}
#define CHECK(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __LINE__)
bool is_error(ctdb::status const& s, ctdb::error e) { return !s && s.error() == e; }

void basic_and_views() {
    ctdb::table<Customer, 2> customers;
    char email[] = "one@example.com";
    CHECK(customers.insert({1, email, 100}));
    email[0] = 'X'; // The database owns its copy, queries borrow that copy.
    CHECK(customers.insert({6, "two@example.com", 200})); // Same initial hash bucket.
    CHECK(is_error(customers.insert({1, "duplicate", 0}), ctdb::error::duplicate_key));
    CHECK(is_error(customers.insert({3, "full", 0}), ctdb::error::capacity));
    std::array<char, 65> oversized{};
    CHECK(is_error(customers.replace(1, {1, {oversized.data(), oversized.size()}, 0}), ctdb::error::text_too_long));
    CHECK(is_error(customers.replace(1, {2, "changed key", 0}), ctdb::error::key_change));
    CHECK(is_error(customers.replace(99, {99, "missing", 0}), ctdb::error::not_found));
    CHECK(customers.with_key(1, [&](Customer row) {
        CHECK(row.email == "one@example.com");
        CHECK(row.credit_cents == 100);
        CHECK(row.email.data() != email);
        CHECK(is_error(customers.erase(1), ctdb::error::readers_active));
        CHECK(is_error(customers.replace(1, row), ctdb::error::readers_active));
        CHECK(is_error(customers.insert({4, "blocked", 0}), ctdb::error::readers_active));
        unsigned matched = 0;
        customers_with_credit.for_each(customers, 100, [&](auto const& projected) {
            if (projected.id == 1) CHECK(projected.email.data() == row.email.data());
            ++matched;
        });
        CHECK(matched == 2);
    }));
    CHECK(!customers.with_key(99, [](auto) { CHECK(false); }));
    CHECK(customers.erase(1));
    CHECK(customers.contains(6)); // Tombstone must preserve the collision chain.
    CHECK(customers.insert({11, "reused", 300}));
    CHECK(customers.size() == 2);
    CHECK(customers.replace(11, {11, "", 400}));
    CHECK(customers.with_key(11, [](Customer row) { CHECK(row.email.empty()); }));
    CHECK(is_error(customers.erase(1), ctdb::error::not_found));

    ctdb::table<Customer, 1> single;
    std::array<char, 64> exact{};
    exact.fill('z');
    for (unsigned i = 0; i < 200; ++i) {
        CHECK(single.insert({i, {exact.data(), exact.size()}, 0}));
        CHECK(single.with_key(i, [&](Customer row) { CHECK(row.email.size() == exact.size()); }));
        CHECK(single.erase(i));
    }
}

void join() {
    ctdb::table<Customer, 4> customers;
    ctdb::table<Order, 8> orders;
    CHECK(customers.insert({1, "one", 10}));
    CHECK(customers.insert({2, "two", 20}));
    CHECK(orders.insert({10, 1, 100}));
    CHECK(orders.insert({11, 1, 200}));
    CHECK(orders.insert({12, 2, 300}));
    CHECK(orders.insert({13, 99, 400})); // Inner join omits unmatched rows; no FK enforcement.
    unsigned count = 0;
    std::int64_t sum = 0;
    orders_by_customer.for_each(orders, customers, [&](Order order, Customer customer) {
        CHECK(order.customer_id == customer.id);
        CHECK(customer.email == (customer.id == 1 ? "one" : "two"));
        CHECK(is_error(customers.erase(2), ctdb::error::readers_active));
        CHECK(is_error(orders.erase(10), ctdb::error::readers_active));
        sum += order.total_cents;
        ++count;
    });
    CHECK(count == 3 && sum == 600);
    CHECK(customers.erase(2));
    CHECK(orders.erase(10));
}

// Independent fixed-array reference model for randomized mutation and query testing.
void randomized() {
    constexpr std::size_t capacity = 17, key_count = 61;
    ctdb::table<Customer, capacity> source;
    std::array<bool, key_count> present{};
    std::array<std::int64_t, key_count> credit{};
    std::array<char, key_count> name{};
    std::size_t count = 0;
    std::uint64_t rng = 0x12345678;
    auto next = [&] { rng = rng * 6364136223846793005ULL + 1; return rng >> 32; };
    for (unsigned step = 0; step < 10'000; ++step) {
        auto key = next() % key_count;
        auto op = next() % 3;
        auto amount = static_cast<std::int64_t>(next() % 1000);
        char label = static_cast<char>('a' + next() % 26);
        Customer input{key, {&label, 1}, amount};
        if (op == 0) {
            auto result = source.insert(input);
            if (present[key]) CHECK(is_error(result, ctdb::error::duplicate_key));
            else if (count == capacity) CHECK(is_error(result, ctdb::error::capacity));
            else { CHECK(result); present[key] = true; credit[key] = amount; name[key] = label; ++count; }
        } else if (op == 1) {
            auto result = source.replace(key, input);
            if (!present[key]) CHECK(is_error(result, ctdb::error::not_found));
            else { CHECK(result); credit[key] = amount; name[key] = label; }
        } else {
            auto result = source.erase(key);
            if (!present[key]) CHECK(is_error(result, ctdb::error::not_found));
            else { CHECK(result); present[key] = false; --count; }
        }
        CHECK(source.size() == count);
        if (step % 19 == 0) {
            std::array<bool, key_count> seen{};
            source.for_each([&](Customer row) {
                CHECK(row.id < key_count);
                CHECK(present[row.id] && !seen[row.id]);
                CHECK(row.credit_cents == credit[row.id]);
                CHECK(row.email.size() == 1 && row.email[0] == name[row.id]);
                seen[row.id] = true;
            });
            CHECK(seen == present);
            seen.fill(false);
            customers_with_credit.for_each(source, 500, [&](auto const& row) { seen[row.id] = true; });
            for (std::size_t i = 0; i < key_count; ++i) {
                CHECK(source.contains(i) == present[i]);
                CHECK(seen[i] == (present[i] && credit[i] >= 500));
            }
        }
    }
}

void exception_unwinds_guards() {
    ctdb::table<Customer, 1> customers;
    CHECK(customers.insert({1, "one", 1}));
    try { customers.for_each([](auto) { throw 42; }); CHECK(false); }
    catch (int value) { CHECK(value == 42); }
    CHECK(customers.replace(1, {1, "after exception", 2}));
    ctdb::table<Order, 1> orders;
    CHECK(orders.insert({1, 1, 10}));
    try { orders_by_customer.for_each(orders, customers, [](auto, auto) { throw 7; }); CHECK(false); }
    catch (int value) { CHECK(value == 7); }
    CHECK(customers.erase(1));
    CHECK(orders.erase(1));
}

void* volatile escaped_allocation = nullptr;
void probe_self_test() {
    {
        allocation_probe::scope counting;
        escaped_allocation = ::operator new(32);
        ::operator delete(escaped_allocation);
    }
    CHECK(allocation_probe::observed.cpp_allocations >= 1);
    CHECK(allocation_probe::observed.c_allocations >= 1);
    CHECK(allocation_probe::observed.deallocations >= 1);
    {
        allocation_probe::scope counting;
        escaped_allocation = std::calloc(2, 32);
        escaped_allocation = std::realloc(escaped_allocation, 128);
        std::free(escaped_allocation);
    }
    CHECK(allocation_probe::observed.c_allocations == 2);
    CHECK(allocation_probe::observed.deallocations == 1);
    escaped_allocation = nullptr;
}
}

int main() {
    using result = decltype(customers_with_credit)::result_type;
    static_assert(std::is_same_v<decltype(result::email), std::string_view>);
    static_assert(std::is_same_v<decltype(result::id), std::uint64_t>);
    probe_self_test();
    {
        // Includes initial construction, all operations, failures, and destruction.
        allocation_probe::scope counting;
        basic_and_views();
        join();
        randomized();
    }
    auto counts = allocation_probe::observed;
    CHECK(counts.cpp_allocations == 0);
    CHECK(counts.c_allocations == 0);
    CHECK(counts.deallocations == 0);
    // Language exception machinery is not part of the no-allocation contract.
    exception_unwinds_guards();
    std::print("Allocation probe: new={}, C allocation={}, free/delete={}\n", counts.cpp_allocations,counts.c_allocations,counts.deallocations);
    std::print("10,000 randomized mutations plus query/view/join/capacity checks: {}\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
