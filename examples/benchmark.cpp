#ifndef CTDB_USE_MODULES
#include <print>
#include <algorithm>
#include <array>
#include <chrono>
#endif
#include "schema.hpp"
#include <ctdb/api.hpp>

namespace {
constexpr std::size_t count = 4096;
constexpr unsigned rounds = 5000;
// Match the generated storage layout for the handwritten scan baseline.
struct RawText { std::array<char, 64> bytes{}; std::size_t size{}; };
struct RawCustomer { std::uint64_t id{}; RawText email; std::int64_t credit_cents{}; };
static_assert(sizeof(RawCustomer) == sizeof(ctdb::detail::layout<Customer>::type));
ctdb::table<Customer, count> customers;
std::array<RawCustomer, count> raw;
std::array<bool, count> live;
using SqlSchema = ctdb::sql::catalog<ctdb::sql::relation<"customers", Customer>>;
inline constexpr ctdb::sql::query<
    "SELECT id, email FROM customers WHERE credit_cents >= $1", SqlSchema> sql_query;

struct measurement { double milliseconds; std::uint64_t checksum; };
template<class Function> measurement measure(Function function) {
    auto start = std::chrono::steady_clock::now();
    auto checksum = function();
    auto end = std::chrono::steady_clock::now();
    return {std::chrono::duration<double, std::milli>(end - start).count(), checksum};
}
std::uint64_t compiled_scan() {
    std::uint64_t checksum = 0;
    for (unsigned r = 0; r < rounds; ++r) {
        // GCC-only benchmark barrier prevents replacing scans with precomputed results.
        asm volatile("" : : "g"(&customers) : "memory");
        customers_with_credit.for_each(customers, (r * 17) % 10'000, [&](auto const& row) {
            checksum += row.id;
        });
    }
    return checksum;
}
std::uint64_t sql_scan() {
    auto db = ctdb::sql::bind<SqlSchema>(customers);
    std::uint64_t checksum = 0;
    for (unsigned r = 0; r < rounds; ++r) {
        asm volatile("" : : "g"(&customers) : "memory");
        sql_query.for_each(db, {.p1 = (r * 17) % 10'000}, [&](auto const& row) {
            checksum += row.id;
        });
    }
    return checksum;
}
std::uint64_t handwritten_scan() {
    std::uint64_t checksum = 0;
    for (unsigned r = 0; r < rounds; ++r) {
        asm volatile("" : : "g"(raw.data()), "g"(live.data()) : "memory");
        auto threshold = (r * 17) % 10'000;
        for (std::size_t i = 0; i < count; ++i)
            if (live[i] && raw[i].credit_cents >= threshold) checksum += raw[i].id;
    }
    return checksum;
}
}
int main() {
    for (std::size_t i = 0; i < count; ++i) {
        auto credit = static_cast<std::int64_t>((i * 7919) % 10'000);
        if (!customers.insert({i, "benchmark@example.com", credit})) return 1;
        raw[i].id = i;
        raw[i].credit_cents = credit;
        live[i] = true;
    }
    auto expected = handwritten_scan();
    if (compiled_scan() != expected || sql_scan() != expected) return 2;
    std::array<double, 9> compiled_times{}, raw_times{}, sql_times{};
    std::uint64_t checksum{};
    for (std::size_t trial = 0; trial < compiled_times.size(); ++trial) {
        measurement generated{}, baseline{}, sql{};
        // Rotate order so each implementation runs first, middle, and last equally often.
        switch (trial % 3) {
        case 0: generated = measure(compiled_scan); sql = measure(sql_scan); baseline = measure(handwritten_scan); break;
        case 1: sql = measure(sql_scan); baseline = measure(handwritten_scan); generated = measure(compiled_scan); break;
        default: baseline = measure(handwritten_scan); generated = measure(compiled_scan); sql = measure(sql_scan); break;
        }
        if (generated.checksum != expected || baseline.checksum != expected || sql.checksum != expected) return 2;
        compiled_times[trial] = generated.milliseconds;
        raw_times[trial] = baseline.milliseconds;
        sql_times[trial] = sql.milliseconds;
        checksum = generated.checksum;
    }
    std::ranges::sort(compiled_times);
    std::ranges::sort(raw_times);
    std::ranges::sort(sql_times);
    std::print("{} rows x {} scans; median of 9, rotating order, warmed data\n", count,rounds);
    std::print("Reflection-template query: {:.3f} ms; SQL-string query: {:.3f} ms; handwritten: {:.3f} ms\n", compiled_times[4],sql_times[4],raw_times[4]);
    std::print("Checksum: {}; reserved table: {} bytes\n", checksum,sizeof(customers));
}
