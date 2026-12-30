#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<class Query,class Database>concept exposes_validated_stage=requires(Query query,Database const& db) {
    query.template execute_stage<ctdb::sql::detail::execution_phase::validated>(db,
        typename Query::parameters{},ctdb::execution::detail::accept_row{},std::span<typename Query::workspace_type>{});
};
struct observed:ctdb::table<T::row_type,16> {
    using base=ctdb::table<T::row_type,16>;
    mutable unsigned scans{},visits{};
    void reset()const {scans=visits=0;}
    template<class F>bool for_each_while(F&& f)const {
        ++scans;return base::for_each_while([&](auto const& row){++visits;return std::invoke(f,row);});
    }
};
int main() {
    observed table;for(int i=0;i<10;++i)require(table.insert({i}));
    auto db=ctdb::sql::bind<C>(table);
    allocation_probe::scope allocations;
    auto check=[&]<class Query>(unsigned expected_scans,unsigned expected_rows) {
        static_assert(!Query::needs_workspace);
        static_assert(!exposes_validated_stage<Query,decltype(db)>);
        table.reset();unsigned count{};
        require(Query{}.execute(db,[&](auto const&){++count;}));
        require(count==expected_rows && table.scans==expected_scans && table.visits==expected_scans*10);
    };
    check.template operator()<Q<"SELECT id+1 AS n FROM t">>(2,10);
    check.template operator()<Q<"SELECT n FROM (SELECT id+1 AS n FROM t) d">>(2,10);
    check.template operator()<Q<"SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT id+1 AS n FROM t) d) d) d) d) d) d">>(2,10);
    check.template operator()<Q<"WITH a AS (SELECT id+1 AS n FROM t), b AS (TABLE a), c AS (TABLE b), d AS (TABLE c) TABLE d">>(2,10);
    // Each newly checked expression adds one validation pass, not a doubling.
    check.template operator()<Q<"SELECT n+1 AS n FROM (SELECT n+1 AS n FROM (SELECT n+1 AS n FROM (SELECT id+1 AS n FROM t) d) d) d">>(5,10);
    check.template operator()<Q<"SELECT n FROM (SELECT n FROM (SELECT id+1 AS n FROM t UNION ALL SELECT 42) d) d">>(3,11);
    check.template operator()<Q<"(SELECT id+1 AS n FROM t UNION ALL SELECT 42) UNION ALL SELECT 43">>(4,12);
    auto fail=[&]<class Query>(ctdb::error expected) {
        unsigned count{};
        auto const result=Query{}.execute(db,[&](auto const&){++count;});
        require(!result && result.error()==expected && count==0);
    };
    fail.template operator()<Q<"SELECT n FROM (SELECT n FROM (SELECT 1/(id-9) AS n FROM t) a) b">>(ctdb::error::division_by_zero);
    fail.template operator()<Q<"WITH a AS (SELECT 1/(id-9) AS n FROM t), b AS (TABLE a), c AS (TABLE b) TABLE c">>(ctdb::error::division_by_zero);
    fail.template operator()<Q<"SELECT n FROM (SELECT id+1 AS n FROM t UNION ALL SELECT 1/0) d">>(ctdb::error::division_by_zero);
    fail.template operator()<Q<"SELECT n FROM (SELECT id+1 AS n FROM t UNION ALL SELECT 'bad') d LIMIT 1">>(ctdb::error::invalid_text_representation);
    // Empty aggregate output must not be published after a failed source read.
    fail.template operator()<Q<"SELECT count(*) FROM (SELECT 1/(id-9) AS n FROM t) d">>(ctdb::error::division_by_zero);
    using Sort=Q<"SELECT count(*) FROM (SELECT id FROM t ORDER BY id) d">;
    std::array<Sort::workspace_type,1> work;unsigned count{};
    auto const full=Sort{}.execute(db,[&](auto const&){++count;},work);
    require(!full && full.error()==ctdb::error::workspace_exhausted && count==0);
    // Validation is scoped to one execution, including parameter snapshots.
    using Dynamic=Q<"SELECT n FROM (SELECT n FROM (SELECT id/$1 AS n FROM t) d) d">;
    auto const bad=Dynamic{}.execute(db,{.p1=0},[&](auto const&){++count;});
    require(!bad && bad.error()==ctdb::error::division_by_zero && count==0);
    table.reset();require(Dynamic{}.execute(db,{.p1=1},[&](auto const&){++count;}));
    require(count==10 && table.scans==2);
    require(table.erase(9));require(table.insert({std::numeric_limits<int>::max()-1}));count=0;
    using Overflow=Q<"SELECT n+1 FROM (SELECT id+1 AS n FROM t) d">;
    auto const overflow=Overflow{}.execute(db,[&](auto const&){++count;});
    require(!overflow && overflow.error()==ctdb::error::numeric_overflow && count==0);
    require(table.erase(std::numeric_limits<int>::max()-1));require(table.insert({9}));
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
