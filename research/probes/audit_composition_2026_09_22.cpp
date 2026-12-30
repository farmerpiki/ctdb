#include <ctdb/sql_mutation.hpp>
#include <print>

using T = ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C = ctdb::sql::catalog<T>;
using Q = ctdb::sql::query<"SELECT $1::integer AS n UNION ALL SELECT $2::integer", C>;

struct counted_source {
    using row_type = T::row_type;
    std::size_t& visited;
    template<class F> void read_scope(F&& f) const { std::invoke(f); }
    template<class F> bool for_each_while(F&& f) const {
        for (std::int32_t id = 1; id <= 100; ++id) {
            ++visited;
            if (!std::invoke(f, row_type{.id = id})) return false;
        }
        return true;
    }
};

int main() {
    namespace d = ctdb::sql::detail;
    for (auto const sql : {"SELECT 1 AS union", "SELECT 1 AS limit UNION SELECT 2"}) {
        try {
            auto const shape = d::split_set(sql);
            std::println("{}: operation={}, right_begin={}, end={}", sql,
                         static_cast<int>(shape.operation), shape.right_begin, shape.end);
        } catch (char const* error) {
            std::println("{}: {}", sql, error);
        }
    }
    auto const leaf = d::parse_select("SELECT 1 AS union");
    std::println("leaf parser accepts alias: {}", leaf.selections[0].alias.view());
    auto const mutation = ctdb::sql::mutation_detail::parse_mutation(
        "INSERT INTO t SELECT 1 AS returning");
    std::println("INSERT source ends at {}, RETURNING detected={}",
                 mutation.source.end, mutation.has_returning);
    constexpr auto plan_parameters = Q::local_plan.parameter_count;
    std::println("composed parameters={}, explicit local adapter parameters={}",
                 Q::parameter_count, plan_parameters);
    std::array<Q::workspace_type, 2> scratch;
    auto rows = d::workspace_member(scratch, &Q::workspace_type::value);
    std::println("workspace view: range={}, const range={}",
                 std::ranges::range<decltype(rows)>,
                 std::ranges::range<decltype(rows) const>);
    using Scan = ctdb::sql::query<"SELECT id FROM t UNION ALL SELECT id FROM t", C>;
    std::size_t visited{}, published{};
    counted_source source{visited};
    std::array<Scan::workspace_type, 1> small;
    auto const result = Scan{}.execute(ctdb::sql::bind<C>(source),
        [&](auto const&) { ++published; }, small);
    std::println("workspace exhausted={}, rows visited={}, published={}",
                 !result && result.error() == ctdb::error::workspace_exhausted,
                 visited, published);
}
