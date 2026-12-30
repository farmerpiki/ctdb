#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#endif
#include "sql_schema.hpp"
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"

namespace {
using namespace sql_example;
using Customer = Customers::row_type;
using Order = Orders::row_type;
using Credit = std::remove_cv_t<decltype(customers_with_credit)>;
using Aliases = ctdb::sql::query<R"SQL(
    /* outer /* nested */ comment */ SeLeCt c.id AS "CustomerId", c.email contact
    FROM customers c -- line comment
    WHERE c.email = 'o''brien@example.com';
)SQL", Schema>;
using Range = ctdb::sql::query<"SELECT id FROM customers WHERE credit_cents > $1 AND credit_cents <= $2 AND id <> 2", Schema>;
using Join = ctdb::sql::query<R"SQL(
    SELECT o.id AS order_id, c.email, o.total_cents
    FROM orders o JOIN customers c ON c.id = o.customer_id WHERE o.total_cents >= $1
)SQL", Schema>;
using SelfJoin = ctdb::sql::query<R"SQL(
    SELECT a.id AS left_id, b.id AS right_id FROM customers a JOIN customers b
    ON a.credit_cents = b.credit_cents WHERE a.id < b.id
)SQL", Schema>;
using TextParam = ctdb::sql::query<"SELECT id, email FROM customers WHERE email != $1", Schema>;
using Star = ctdb::sql::query<"SELECT c.* FROM customers AS c WHERE id = $1", Schema>;
using PointResidual = ctdb::sql::query<"SELECT id FROM customers WHERE id=$1 AND (credit_cents >= $2 OR credit_cents=-5)", Schema>;
using PointStats = ctdb::sql::query<"SELECT COUNT(*) AS n, MAX(credit_cents) AS hi FROM customers WHERE id=$1", Schema>;
using PointJoin = ctdb::sql::query<"SELECT o.id, c.email FROM orders o JOIN customers c ON o.customer_id=c.id WHERE o.id=$1", Schema>;
using PointContradiction = ctdb::sql::query<"SELECT id FROM customers WHERE id=$1 AND id=$2", Schema>;
static_assert(Star::uses_primary_key_lookup && PointResidual::uses_primary_key_lookup && PointJoin::uses_primary_key_lookup);
using Negative = ctdb::sql::query<"SELECT id FROM customers WHERE credit_cents >= -5 AND credit_cents < 0", Schema>;
using Column = ctdb::sql::query<"SELECT id FROM orders WHERE customer_id = id", Schema>;
using Reused = ctdb::sql::query<"SELECT id FROM customers WHERE id >= $1 AND credit_cents >= $1", Schema>;
using Quoted = ctdb::sql::create_table<R"SQL(CREATE TABLE "Flags" (
    "Id" SMALLINT, enabled BOOLEAN NOT NULL, count INTEGER NOT NULL, "order" BIGINT NOT NULL,
    PRIMARY KEY ("Id")))SQL">;
using FlagsSchema = ctdb::sql::catalog<Quoted>;
using FlagsQuery = ctdb::sql::query<R"SQL(SELECT "Id" AS flag_id, enabled FROM "Flags" WHERE enabled = TRUE AND count >= $1)SQL", FlagsSchema>;

using BareFlag = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE f.enabled)SQL", FlagsSchema>;
using NegatedFlag = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE NOT f.enabled)SQL", FlagsSchema>;
using IsTrue = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE f.enabled IS TRUE)SQL", FlagsSchema>;
using IsFalse = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE f.enabled IS FALSE)SQL", FlagsSchema>;
using IsNotTrue = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE f.enabled IS NOT TRUE)SQL", FlagsSchema>;
using IsNotFalse = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE f.enabled IS NOT FALSE)SQL", FlagsSchema>;
using FlagPrecedence = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE NOT f.enabled OR f.enabled AND f.count = 0)SQL", FlagsSchema>;
using FlagParentheses = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE NOT (f.enabled OR f.count = 0))SQL", FlagsSchema>;
using FlagPage = ctdb::sql::query<R"SQL(SELECT f."Id" AS id FROM "Flags" f WHERE f.enabled ORDER BY f."Id" LIMIT 1)SQL", FlagsSchema>;

using InList = ctdb::sql::query<"SELECT id FROM customers WHERE id IN ($1, 3, 3) OR id = 5 AND credit_cents BETWEEN -5 AND 0", Schema>;
using NotIn = ctdb::sql::query<"SELECT id FROM customers WHERE id NOT IN (1, 3) AND credit_cents NOT BETWEEN 1 AND $1", Schema>;
using TextIn = ctdb::sql::query<"SELECT id FROM customers WHERE email IN ('ana@example.com', $1)", Schema>;
using Between = ctdb::sql::query<"SELECT id FROM customers WHERE id BETWEEN $1 AND $2 AND NOT (id IN (2, 4))", Schema>;
using Logic = ctdb::sql::query<"SELECT id FROM customers WHERE id = 1 OR id = 2 AND credit_cents >= 10000", Schema>;
using Grouped = ctdb::sql::query<"SELECT id FROM customers WHERE NOT (id = 1 OR id = 2) AND (credit_cents >= $1 OR email = $2)", Schema>;
using SortedPage = ctdb::sql::query<"SELECT id, email, credit_cents AS credit FROM customers ORDER BY credit DESC, id ASC LIMIT $1 OFFSET $2", Schema>;
using OrdinalSort = ctdb::sql::query<"SELECT id, credit_cents AS credit FROM customers ORDER BY 2 ASC, 1 DESC", Schema>;
using Page = ctdb::sql::query<"SELECT id FROM customers WHERE credit_cents >= 0 LIMIT 2 OFFSET 1", Schema>;
using AllPage = ctdb::sql::query<"SELECT id FROM customers OFFSET 100 LIMIT ALL", Schema>;
using ZeroPage = ctdb::sql::query<"SELECT c.id FROM customers c JOIN orders o ON c.id = o.customer_id LIMIT 0", Schema>;
using Stats = ctdb::sql::query<"SELECT COUNT(*) AS n, COUNT(email) AS emails, MIN(credit_cents) AS lo, MAX(credit_cents) AS hi FROM customers WHERE credit_cents >= $1", Schema>;
using JoinStats = ctdb::sql::query<"SELECT COUNT(*) AS n, MAX(o.total_cents) AS hi FROM orders o JOIN customers c ON o.customer_id = c.id", Schema>;
using Sum = ctdb::sql::query<R"SQL(SELECT COUNT(*) AS n, SUM(count) AS total, MIN(count) AS lo, MAX(count) AS hi FROM "Flags" WHERE count >= $1)SQL", FlagsSchema>;
using LogicalBits = ctdb::sql::query<R"SQL(
    SELECT BOOL_AND(enabled), EVERY(enabled), BOOL_OR(enabled),
           BIT_AND("Id") AS and16, BIT_OR("Id") AS or16, BIT_XOR("Id") AS xor16,
           BIT_AND(count) AS and32, BIT_OR(count) AS or32, BIT_XOR(count) AS xor32,
           BIT_AND("order") AS and64, BIT_OR("order") AS or64, BIT_XOR("order") AS xor64
    FROM "Flags" WHERE "Id" BETWEEN $1 AND $2
)SQL", FlagsSchema>;
static_assert(std::same_as<decltype(LogicalBits::result_type::bool_and), std::optional<bool>>);
static_assert(std::same_as<decltype(LogicalBits::result_type::and16), std::optional<std::int16_t>>);
static_assert(std::same_as<decltype(LogicalBits::result_type::and32), std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(LogicalBits::result_type::and64), std::optional<std::int64_t>>);
static_assert(!LogicalBits::needs_workspace);
using EmptySort = ctdb::sql::query<"SELECT id FROM customers WHERE FALSE ORDER BY id", Schema>;
using JoinPage = ctdb::sql::query<"SELECT o.id FROM orders o JOIN customers c ON o.customer_id = c.id LIMIT 1 OFFSET 1", Schema>;
using NestedPage = ctdb::sql::query<"SELECT a.id AS aid, b.id AS bid FROM customers a JOIN customers b ON a.credit_cents = b.credit_cents LIMIT 2 OFFSET 1", Schema>;

unsigned failures{};
void check(bool valid, char const* expression, int line) {
    if (!valid) {
        ++failures;
        bool previous = allocation_probe::enabled;
        allocation_probe::enabled = false;
        std::print(stderr, "SQL test line {}: {}\n", line,expression);
        allocation_probe::enabled = previous;
    }
}
#define CHECK(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __LINE__)
constexpr std::array<Customer, 5> seed_customers{{
    {1, "ana@example.com", 25'000}, {2, "ben@example.com", 5'000},
    {3, "o'brien@example.com", 25'000}, {4, "zero@example.com", 0}, {5, "neg@example.com", -5}}};
constexpr std::array<Order, 4> seed_orders{{{101, 1, 12'000}, {102, 2, 3'000}, {103, 3, 18'000}, {104, 99, 100}}};
struct fixture {
    ctdb::table<Customer, 8> customers;
    ctdb::table<Order, 8> orders;
    fixture() {
        for (auto c : seed_customers) CHECK(customers.insert(c));
        for (auto o : seed_orders) CHECK(orders.insert(o));
    }
    auto bind() { return ctdb::sql::bind<Schema>(customers, orders); }
};
using Parents = ctdb::sql::create_table<"CREATE TABLE parents (id BIGINT PRIMARY KEY, name TEXT NOT NULL)", 8>;
using Children = ctdb::sql::create_table<"CREATE TABLE children (id BIGINT PRIMARY KEY, parent BIGINT NOT NULL REFERENCES parents(id))">;
using Nodes = ctdb::sql::create_table<"CREATE TABLE nodes (id BIGINT PRIMARY KEY, parent BIGINT NOT NULL REFERENCES nodes(id))">;
struct AnnotatedChild {
    [[= ctdb::primary_key{}]] std::int64_t id;
    [[= ctdb::sql::references{"parents", "id"}]] std::int64_t parent;
};
void exercise_database() {
    using Catalog = ctdb::sql::catalog<Parents, Children>;
    ctdb::database<Catalog, 2, 3> owner;
    static_assert(std::is_const_v<std::remove_reference_t<decltype(owner.get_table<"parents">())>>);
    CHECK(owner.insert<"children">({1, 7}).error() == ctdb::error::foreign_key_violation);
    CHECK(owner.insert<"parents">({7, "seven"}));
    CHECK(owner.insert<"parents">({8, "eight"}));
    CHECK(owner.insert<"parents">({9, "nine"}).error() == ctdb::error::capacity);
    CHECK(owner.insert<"children">({1, 7}));
    CHECK(owner.insert<"children">({1, 7}).error() == ctdb::error::duplicate_key);
    CHECK(owner.erase<"parents">(7).error() == ctdb::error::referenced_row);
    CHECK(owner.replace<"children">(1, {1, 9}).error() == ctdb::error::foreign_key_violation);
    owner.get_table<"children">().with_key(1, [&](auto row) { CHECK(row.parent == 7); });
    CHECK(owner.replace<"parents">(7, {7, "too long name"}).error() == ctdb::error::text_too_long);
    CHECK(owner.replace<"parents">(7, {9, "nine"}).error() == ctdb::error::key_change);
    CHECK(owner.replace<"children">(99, {99, 7}).error() == ctdb::error::not_found);
    using Read = ctdb::sql::query<"SELECT id FROM parents", Catalog>;
    unsigned visits = 0;
    Read{}.for_each(owner.view(), [&](auto) {
        ++visits;
        CHECK(owner.insert<"children">({2, 7}).error() == ctdb::error::readers_active);
        CHECK(owner.replace<"children">(1, {1, 8}).error() == ctdb::error::readers_active);
        CHECK(owner.erase<"children">(1).error() == ctdb::error::readers_active);
    });
    CHECK(visits == 2);
    CHECK(owner.replace<"children">(1, {1, 8}));
    CHECK(owner.erase<"parents">(7));
    CHECK(owner.erase<"parents">(8).error() == ctdb::error::referenced_row);
    CHECK(owner.erase<"children">(1));
    CHECK(owner.erase<"parents">(8));
    CHECK(owner.erase<"parents">(8).error() == ctdb::error::not_found);
    ctdb::database<ctdb::sql::catalog<Nodes>, 3> nodes;
    CHECK(nodes.insert<"nodes">({1, 1}));
    CHECK(nodes.insert<"nodes">({2, 1}));
    CHECK(nodes.erase<"nodes">(1).error() == ctdb::error::referenced_row);
    CHECK(nodes.replace<"nodes">(2, {2, 2}));
    CHECK(nodes.erase<"nodes">(1));
    CHECK(nodes.erase<"nodes">(2));
    using Mixed = ctdb::sql::catalog<Parents, ctdb::sql::relation<"children", AnnotatedChild>>;
    ctdb::database<Mixed, 2, 2> mixed;
    CHECK(mixed.insert<"children">({1, 7}).error() == ctdb::error::foreign_key_violation);
    CHECK(mixed.insert<"parents">({7, "seven"}));
    CHECK(mixed.insert<"children">({1, 7}));
    CHECK(mixed.erase<"parents">(7).error() == ctdb::error::referenced_row);
    unsigned seen = 0;
    CHECK(!mixed.get_table<"parents">().for_each_while([&](auto) { ++seen; return false; }));
    CHECK(seen == 1);
    CHECK(mixed.get_table<"parents">().for_each_while([](auto) { return true; }));
}
void exercise() {
    {
        fixture data; unsigned count{};
        InList{}.for_each(data.bind(), {.p1=1}, [&](auto row){ CHECK(row.id==1 || row.id==3 || row.id==5); ++count; });
        CHECK(count==3); count=0;
        NotIn{}.for_each(data.bind(), {.p1=10000}, [&](auto row){ CHECK(row.id==4 || row.id==5); ++count; });
        CHECK(count==2);
    }

    static_assert(std::is_same_v<decltype(Customer::id), std::int64_t>);
    static_assert(std::is_same_v<decltype(Customer::email), std::string_view>);
    static_assert(std::is_same_v<decltype(Credit::parameters::p1), std::optional<std::int64_t>>);
    static_assert(std::is_same_v<decltype(TextParam::parameters::p1), std::optional<std::string_view>>);
    static_assert(std::is_same_v<decltype(Aliases::result_type::CustomerId), std::int64_t>);
    static_assert(std::is_same_v<decltype(Quoted::row_type::Id), std::int16_t>);
    static_assert(std::is_same_v<decltype(FlagsQuery::parameters::p1), std::optional<std::int32_t>>);
    static_assert(Join::uses_primary_key_join);
    static_assert(!SelfJoin::uses_primary_key_join);
    static_assert(Reused::parameter_count == 1);
    fixture f;
    auto db = f.bind();
    unsigned stopped = 0;
    using Native = ctdb::select_ge<Customer, ^^Customer::credit_cents, ^^Customer::id>;
    CHECK(!Native{}.for_each_while(f.customers, 0, [&](auto row) {
        ++stopped; CHECK(row.id == 1); return false;
    }));
    CHECK(stopped == 1);
    stopped = 0;
    using NativeJoin = ctdb::indexed_join<^^Order::customer_id, ^^Customer::id>;
    CHECK(!NativeJoin{}.for_each_while(f.orders, f.customers, [&](auto, auto) {
        ++stopped; return false;
    }));
    CHECK(stopped == 1);
    CHECK(NativeJoin{}.for_each_while(f.orders, f.customers, [](auto, auto) { return true; }));
    unsigned count = 0;
    Credit{}.for_each(db, {.p1 = 10'000}, [&](Credit::result_type const& row) {
        CHECK(row.id == 1 || row.id == 3); ++count;
        CHECK(f.customers.with_key(row.id, [&](Customer original) { CHECK(original.email.data() == row.email.data()); }));
        auto rejected = f.customers.erase(row.id);
        CHECK(!rejected && rejected.error() == ctdb::error::readers_active);
    });
    CHECK(count == 2);
    Credit::parameters bound{.p1 = 10'000};
    count = 0;
    Credit{}.for_each(db, bound, [&](auto const&) { ++count; bound.p1 = 1'000'000; });
    CHECK(count == 2); // Bind scalar values once, even if the caller changes its parameter object.
    count = 0;
    Aliases{}.for_each(db, [&](auto const& row) { CHECK(row.CustomerId == 3 && row.contact == "o'brien@example.com"); ++count; });
    CHECK(count == 1);
    count = 0;
    Range{}.for_each(db, {.p1 = 0, .p2 = 25'000}, [&](auto const& row) { CHECK(row.id == 1 || row.id == 3); ++count; });
    CHECK(count == 2);
    std::int64_t total = 0;
    Join{}.for_each(db, {.p1 = 10'000}, [&](auto const& row) {
        total += row.total_cents;
        auto rejected = f.orders.erase(row.order_id);
        CHECK(!rejected && rejected.error() == ctdb::error::readers_active);
        rejected = f.customers.erase(2);
        CHECK(!rejected && rejected.error() == ctdb::error::readers_active);
    });
    CHECK(total == 30'000);
    count = 0;
    SelfJoin{}.for_each(db, [&](auto const& row) { CHECK(row.left_id == 1 && row.right_id == 3); ++count; });
    CHECK(count == 1);
    count = 0;
    Star{}.for_each(db, {.p1 = 2}, [&](auto const& row) { CHECK(row.email == "ben@example.com" && row.credit_cents == 5'000); ++count; });
    CHECK(count == 1);
    count = 0;
    Negative{}.for_each(db, [&](auto const& row) { CHECK(row.id == 5); ++count; });
    CHECK(count == 1);
    Column{}.for_each(db, [](auto const&) { CHECK(false); });
    count = 0;
    TextParam{}.for_each(db, {.p1 = "ana@example.com"}, [&](auto const& row) { CHECK(row.id != 1); ++count; });
    CHECK(count == 4);
    ctdb::table<Quoted::row_type, 2> flags;
    CHECK(flags.insert({1, true, 3, 8}));
    CHECK(flags.insert({2, false, 4, 9}));
    auto flag_db = ctdb::sql::bind<FlagsSchema>(flags);
    count = 0;
    FlagsQuery{}.for_each(flag_db, {.p1 = 2}, [&](auto const& row) { CHECK(row.flag_id == 1 && row.enabled); ++count; });
    CHECK(count == 1);

    count = 0;
    CHECK(BareFlag{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 1); ++count; }));
    CHECK(count == 1);
    count = 0;
    CHECK(NegatedFlag{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 2); ++count; }));
    CHECK(count == 1);
    count = 0;
    CHECK(IsTrue{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 1); ++count; }));
    CHECK(count == 1);
    count = 0;
    CHECK(IsFalse{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 2); ++count; }));
    CHECK(count == 1);
    count = 0;
    CHECK(IsNotTrue{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 2); ++count; }));
    CHECK(count == 1);
    count = 0;
    CHECK(IsNotFalse{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 1); ++count; }));
    CHECK(count == 1);
    count = 0;
    CHECK(FlagPrecedence{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 2); ++count; }));
    CHECK(count == 1);
    count = 0;
    CHECK(FlagParentheses{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 2); ++count; }));
    CHECK(count == 1);
    count = 0;
    std::array<FlagPage::workspace_type, 1> flag_page;
    CHECK(FlagPage{}.execute(flag_db, [&](auto const& row) { CHECK(row.id == 1); ++count; }, flag_page));
    CHECK(count == 1);

    static_assert(std::same_as<decltype(Stats::result_type::lo), std::optional<std::int64_t>>);
    static_assert(std::same_as<decltype(Sum::result_type::total), std::optional<std::int64_t>>);
    static_assert(SortedPage::needs_workspace && Stats::requires_checked_execution);
    count = 0;
    Logic{}.for_each(db, [&](auto const& row) { CHECK(row.id == 1); ++count; });
    CHECK(count == 1); // AND binds more tightly than OR.
    count = 0;
    Grouped{}.for_each(db, {.p1 = 0, .p2 = "neg@example.com"}, [&](auto const& row) { CHECK(row.id >= 3); ++count; });
    CHECK(count == 3);
    std::array<SortedPage::workspace_type, 5> workspace;
    std::array<std::int64_t, 2> selected{};
    count = 0;
    CHECK(SortedPage{}.execute(db, {.p1 = 2, .p2 = 1}, [&](auto const& row) {
        CHECK(count < selected.size()); selected[count++] = row.id;
        CHECK(f.customers.with_key(row.id, [&](Customer original) { CHECK(row.email.data() == original.email.data()); }));
        auto rejected = f.customers.replace(1, {1, "blocked", 0});
        CHECK(!rejected && rejected.error() == ctdb::error::readers_active);
    }, workspace));
    CHECK(count == 2 && selected[0] == 3 && selected[1] == 2);
    unsigned best_count{};
    CHECK(SortedPage{}.execute(db,{.p1=1,.p2=0},[&](auto const&){++best_count;},std::span(workspace).first(1)));
    CHECK(best_count==1);
    auto insufficient = SortedPage{}.execute(db, {.p1 = 1, .p2 = 0}, [](auto const&) { CHECK(false); }, std::span(workspace).first(0));
    CHECK(!insufficient && insufficient.error() == ctdb::error::workspace_exhausted);
    auto invalid = SortedPage{}.execute(db, {.p1 = -1, .p2 = 0}, [](auto const&) { CHECK(false); }, workspace);
    CHECK(!invalid && invalid.error() == ctdb::error::invalid_pagination);
    invalid = SortedPage{}.execute(db, {.p1 = 1, .p2 = -1}, [](auto const&) { CHECK(false); }, workspace);
    CHECK(!invalid && invalid.error() == ctdb::error::invalid_pagination);
    CHECK(SortedPage{}.execute(db, {.p1 = 0, .p2 = 0}, [](auto const&) { CHECK(false); }));
    CHECK(EmptySort{}.execute(db, [](auto const&) { CHECK(false); }));
    count = 0;
    Page{}.for_each(db, [&](auto const& row) { CHECK(row.id == static_cast<std::int64_t>(count + 2)); ++count; });
    CHECK(count == 2);
    AllPage{}.for_each(db, [](auto const&) { CHECK(false); });
    ZeroPage{}.for_each(db, [](auto const&) { CHECK(false); });
    count = 0;
    JoinPage{}.for_each(db, [&](auto const& row) { CHECK(row.id == 102); ++count; });
    CHECK(count == 1);
    count = 0;
    NestedPage{}.for_each(db, [&](auto const& row) {
        if (count == 0) CHECK(row.aid == 1 && row.bid == 3);
        else CHECK(row.aid == 2 && row.bid == 2);
        ++count;
    });
    CHECK(count == 2);
    count = 0;
    CHECK(Stats{}.execute(db, {.p1 = 0}, [&](auto const& row) { CHECK(row.n == 4 && row.emails == 4 && row.lo == 0 && row.hi == 25'000); ++count; }));
    CHECK(count == 1);
    CHECK(Stats{}.execute(db, {.p1 = 30'000}, [&](auto const& row) { CHECK(row.n == 0 && row.emails == 0 && !row.lo && !row.hi); }));
    CHECK(JoinStats{}.execute(db, [&](auto const& row) { CHECK(row.n == 3 && row.hi == 18'000); }));
    CHECK(Sum{}.execute(flag_db, {.p1 = 0}, [&](auto const& row) { CHECK(row.n == 2 && row.total == 7 && row.lo == 3 && row.hi == 4); }));
    CHECK(Sum{}.execute(flag_db, {.p1 = 10}, [&](auto const& row) { CHECK(row.n == 0 && !row.total && !row.lo && !row.hi); }));
    count = 0;
    CHECK(LogicalBits{}.execute(flag_db, {.p1=1,.p2=2}, [&](auto const& row) {
        CHECK(row.bool_and == false && row.every == false && row.bool_or == true);
        CHECK(row.and16 == 0 && row.or16 == 3 && row.xor16 == 3);
        CHECK(row.and32 == 0 && row.or32 == 7 && row.xor32 == 7);
        CHECK(row.and64 == 8 && row.or64 == 9 && row.xor64 == 1);
        ++count;
    }));
    CHECK(count == 1);
    for (std::int16_t id : {1, 2}) {
        CHECK(LogicalBits{}.execute(flag_db, {.p1=id,.p2=id}, [&](auto const& row) {
            CHECK(row.bool_and == (id == 1) && row.every == (id == 1) && row.bool_or == (id == 1));
            CHECK(row.and16 == id && row.or16 == id && row.xor16 == id);
        }));
    }
    count = 0;
    CHECK(LogicalBits{}.execute(flag_db, {.p1=3,.p2=4}, [&](auto const& row) {
        template for (constexpr auto member : std::define_static_array(ctdb::detail::members<LogicalBits::result_type>()))
            CHECK(!row.[:member:].has_value());
        ++count;
    }));
    CHECK(count == 1);
    // Signed extrema exercise every integer width without numeric promotion or overflow.
    ctdb::table<Quoted::row_type, 2> signed_flags;
    CHECK(signed_flags.insert({std::numeric_limits<std::int16_t>::min(), true,
        std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int64_t>::min()}));
    CHECK(signed_flags.insert({-1, true, -1, -1}));
    auto signed_db = ctdb::sql::bind<FlagsSchema>(signed_flags);
    CHECK(LogicalBits{}.execute(signed_db, {.p1=std::numeric_limits<std::int16_t>::min(),.p2=-1},
        [&](auto const& row) {
            CHECK(row.bool_and == true && row.every == true && row.bool_or == true);
            CHECK(row.and16 == std::numeric_limits<std::int16_t>::min() && row.or16 == -1 &&
                  row.xor16 == std::numeric_limits<std::int16_t>::max());
            CHECK(row.and32 == std::numeric_limits<std::int32_t>::min() && row.or32 == -1 &&
                  row.xor32 == std::numeric_limits<std::int32_t>::max());
            CHECK(row.and64 == std::numeric_limits<std::int64_t>::min() && row.or64 == -1 &&
                  row.xor64 == std::numeric_limits<std::int64_t>::max());
        }));
    std::optional<std::int64_t> sum_state = std::numeric_limits<std::int64_t>::max();
    CHECK(!ctdb::sql::detail::checked_sum(sum_state, 1));
    CHECK(sum_state == std::numeric_limits<std::int64_t>::max());
    sum_state = std::numeric_limits<std::int64_t>::min();
    CHECK(!ctdb::sql::detail::checked_sum(sum_state, -1));
    CHECK(sum_state == std::numeric_limits<std::int64_t>::min());
    CHECK(ctdb::sql::detail::checked_sum(sum_state, 1));

    // Differential threshold/join checks against direct loops, across updates.
    std::uint64_t random = 12345;
    for (unsigned step = 0; step < 1000; ++step) {
        random = random * 6364136223846793005ULL + 1;
        auto threshold = static_cast<std::int64_t>((random >> 32) % 30'000) - 100;
        std::int64_t sql_sum = 0, reference = 0;
        Credit{}.for_each(db, {.p1 = threshold}, [&](auto const& row) { sql_sum += row.id; });
        f.customers.for_each([&](Customer row) { if (row.credit_cents >= threshold) reference += row.id; });
        CHECK(sql_sum == reference);
        sql_sum = reference = 0;
        Join{}.for_each(db, {.p1 = threshold}, [&](auto const& row) { sql_sum += row.total_cents; });
        f.orders.for_each([&](Order order) {
            f.customers.for_each([&](Customer c) {
                if (order.customer_id == c.id && order.total_cents >= threshold) reference += order.total_cents;
            });
        });
        CHECK(sql_sum == reference);
        CHECK(f.customers.replace(1, {1, "updated", threshold}));
    }
    std::array<char, 65> too_long{};
    auto rejected = f.customers.replace(1, {1, {too_long.data(), too_long.size()}, 0});
    CHECK(!rejected && rejected.error() == ctdb::error::text_too_long);
}

// Produce the same SQL and expected rows for an optional real-PostgreSQL comparison.
// Printing is deliberately outside the allocation-counted execution tests.
template<class Query, class Database>
void differential_case(bool script, char const* label, Database const& db,
                       typename Query::parameters params, char const* arguments) {
    if (script) {
        std::print("\\echo CASE {}\nPREPARE {} AS {};\nEXECUTE {}{};\n", label,label,Query::sql_text,label,arguments);
    } else {
        std::print("CASE {}\n", label);
        std::array<typename Query::workspace_type, 32> workspace;
        auto result = Query{}.execute(db, params, [](auto const& row) {
            using Row = std::remove_cvref_t<decltype(row)>;
            bool first = true;
            template for (constexpr auto member : std::define_static_array(ctdb::detail::members<Row>())) {
                if (!first) std::putchar('|');
                first = false;
                auto value = row.[:member:];
                if constexpr (std::same_as<decltype(value), std::string_view>)
                    std::print("{}", value);
                else if constexpr (requires { value.has_value(); }) {
                    if (value) {
                        if constexpr (std::same_as<typename decltype(value)::value_type, bool>)
                            std::putchar(*value ? 't' : 'f');
                        else std::print("{}", static_cast<long long>(*value));
                    }
                }
                else if constexpr (std::same_as<decltype(value), bool>) std::putchar(value ? 't' : 'f');
                else std::print("{}", static_cast<long long>(value));
            }
            std::putchar('\n');
        }, workspace);
        CHECK(result);
    }
}
void postgres_output(bool script) {
    fixture f;
    auto db = f.bind();
    ctdb::table<Quoted::row_type, 2> flags;
    CHECK(flags.insert({1, true, 3, 8})); CHECK(flags.insert({2, false, 4, 9}));
    auto flag_db = ctdb::sql::bind<FlagsSchema>(flags);
    if (script) {
        std::print("SET standard_conforming_strings=on;\n{};\n{};\n{};\n", Customers::sql_text,Orders::sql_text,Quoted::sql_text);
        std::print("INSERT INTO customers VALUES (1,'ana@example.com',25000),(2,'ben@example.com',5000),(3,'o''brien@example.com',25000),(4,'zero@example.com',0),(5,'neg@example.com',-5);\n");
        std::print("INSERT INTO orders VALUES (101,1,12000),(102,2,3000),(103,3,18000),(104,99,100);\n");
        std::print("INSERT INTO \"Flags\" VALUES (1,true,3,8),(2,false,4,9);\n");
    }
    differential_case<Credit>(script, "credit", db, {.p1 = 10'000}, "(10000)");
    differential_case<Aliases>(script, "aliases", db, {}, "");
    differential_case<Range>(script, "range_filter", db, {.p1 = 0, .p2 = 25'000}, "(0,25000)");
    differential_case<Join>(script, "joined", db, {.p1 = 10'000}, "(10000)");
    differential_case<SelfJoin>(script, "self_join", db, {}, "");
    differential_case<TextParam>(script, "text_param", db, {.p1 = "ana@example.com"}, "('ana@example.com')");
    differential_case<Star>(script, "star", db, {.p1 = 2}, "(2)");
    differential_case<Star>(script, "point_miss", db, {.p1 = 99}, "(99)");
    differential_case<PointResidual>(script, "point_residual_pass", db, {.p1 = 1, .p2 = 10000}, "(1,10000)");
    differential_case<PointResidual>(script, "point_residual_fail", db, {.p1 = 2, .p2 = 10000}, "(2,10000)");
    differential_case<PointStats>(script, "point_empty_aggregate", db, {.p1 = 99}, "(99)");
    differential_case<PointJoin>(script, "point_join", db, {.p1 = 101}, "(101)");
    differential_case<PointContradiction>(script, "point_contradiction", db, {.p1 = 1, .p2 = 2}, "(1,2)");
    differential_case<Negative>(script, "negative", db, {}, "");
    differential_case<Column>(script, "column_filter", db, {}, "");
    differential_case<Reused>(script, "reused_parameter", db, {.p1 = 2}, "(2)");
    differential_case<FlagsQuery>(script, "flags", flag_db, {.p1 = 2}, "(2)");
    differential_case<InList>(script, "in_list_precedence", db, {.p1=1}, "(1)");
    differential_case<NotIn>(script, "not_in_between", db, {.p1=10000}, "(10000)");
    differential_case<TextIn>(script, "text_in", db, {.p1="neg@example.com"}, "('neg@example.com')");
    differential_case<Between>(script, "between", db, {.p1=1,.p2=5}, "(1,5)");
    differential_case<Between>(script, "between_reversed", db, {.p1=5,.p2=1}, "(5,1)");
    differential_case<Logic>(script, "logic", db, {}, "");
    differential_case<Grouped>(script, "grouped", db, {.p1 = 0, .p2 = "neg@example.com"}, "(0,'neg@example.com')");
    differential_case<SortedPage>(script, "ordered_page", db, {.p1 = 2, .p2 = 1}, "(2,1)");
    differential_case<OrdinalSort>(script, "ordered_ordinals", db, {}, "");
    differential_case<ZeroPage>(script, "zero_page", db, {}, "");
    differential_case<AllPage>(script, "all_page", db, {}, "");
    differential_case<Stats>(script, "stats", db, {.p1 = 0}, "(0)");
    differential_case<Stats>(script, "empty_stats", db, {.p1 = 30000}, "(30000)");
    differential_case<JoinStats>(script, "join_stats", db, {}, "");
    differential_case<Sum>(script, "sum_values", flag_db, {.p1 = 0}, "(0)");
    differential_case<Sum>(script, "empty_sum", flag_db, {.p1 = 10}, "(10)");
    differential_case<LogicalBits>(script, "logical_bits", flag_db, {.p1=1,.p2=2}, "(1,2)");
    differential_case<LogicalBits>(script, "logical_bits_true", flag_db, {.p1=1,.p2=1}, "(1,1)");
    differential_case<LogicalBits>(script, "logical_bits_false", flag_db, {.p1=2,.p2=2}, "(2,2)");
    differential_case<LogicalBits>(script, "logical_bits_empty", flag_db, {.p1=3,.p2=4}, "(3,4)");
    differential_case<BareFlag>(script, "bareflag", flag_db, {}, "");
    differential_case<NegatedFlag>(script, "negatedflag", flag_db, {}, "");
    differential_case<IsTrue>(script, "istrue", flag_db, {}, "");
    differential_case<IsFalse>(script, "isfalse", flag_db, {}, "");
    differential_case<IsNotTrue>(script, "isnottrue", flag_db, {}, "");
    differential_case<IsNotFalse>(script, "isnotfalse", flag_db, {}, "");
    differential_case<FlagPrecedence>(script, "flagprecedence", flag_db, {}, "");
    differential_case<FlagParentheses>(script, "flagparentheses", flag_db, {}, "");
    differential_case<FlagPage>(script, "flagpage", flag_db, {}, "");
    CHECK(flags.replace(1, {1,true,std::numeric_limits<std::int32_t>::min(),std::numeric_limits<std::int64_t>::min()}));
    CHECK(flags.replace(2, {2,true,-1,-1}));
    if (script) std::print("UPDATE \"Flags\" SET enabled=true,count=-2147483648,\"order\"=-9223372036854775808 WHERE \"Id\"=1; UPDATE \"Flags\" SET enabled=true,count=-1,\"order\"=-1 WHERE \"Id\"=2;\n");
    differential_case<LogicalBits>(script, "logical_bits_signed", flag_db, {.p1=1,.p2=2}, "(1,2)");
}
}
int main(int argc, char** argv) {
    if (argc == 2) {
        std::string_view mode(argv[1]);
        if (mode != "--postgres-script" && mode != "--postgres-expected") return 2;
        postgres_output(mode == "--postgres-script");
        return failures ? 1 : 0;
    }
    {
        allocation_probe::scope counting;
        exercise();
        exercise_database();
    }
    auto counts = allocation_probe::observed;
    CHECK(counts.cpp_allocations == 0 && counts.c_allocations == 0 && counts.deallocations == 0);
    std::print("SQL-generated schemas/queries: new={}, C allocation={}, free/delete={}; {}\n", counts.cpp_allocations,counts.c_allocations,counts.deallocations,failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
