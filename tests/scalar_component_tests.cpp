#include <ctdb/query_api.hpp>
#include <ctdb/memory_api.hpp>
#include "allocation_probe.hpp"

using Definition=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using Schema=ctdb::sql::catalog<Definition>;
template<ctdb::sql::fixed_string SQL> using Q=ctdb::sql::query<SQL,Schema>;

static_assert(ctdb::sql::detail::component_scalar(ctdb::sql::detail::scalar_kind::make_date));
static_assert(ctdb::sql::detail::component_scalar(ctdb::sql::detail::scalar_kind::width_bucket));
static_assert(Q<"SELECT make_date($1,$2,$3) AS v">::parameter_count==3);
static_assert(Q<"SELECT width_bucket($1,$2,$3,$4) AS v">::parameter_count==4);

int main() {
    ctdb::database<Schema,4> db;
    if(!db.insert<"t">({1}) || !db.insert<"t">({2}))return 1;
    allocation_probe::scope allocations;
    bool valid=true;
    auto count=[&](auto query) {
        if(!query.execute(db.view(),[&](auto const& row){valid=valid && row.yes==2 && row.no==0;}))valid=false;
    };
    // Reusing reductions must include the operation payload, not merely children.
    count(Q<"SELECT count(*) FILTER (WHERE extract(hour FROM TIMESTAMP '2000-01-01 12:30:00')=12) AS yes,count(*) FILTER (WHERE extract(minute FROM TIMESTAMP '2000-01-01 12:30:00')=12) AS no FROM t">{});
    count(Q<"SELECT count(*) FILTER (WHERE date_trunc('day',TIMESTAMP '2000-01-01 12:30:00')=TIMESTAMP '2000-01-01') AS yes,count(*) FILTER (WHERE date_trunc('hour',TIMESTAMP '2000-01-01 12:30:00')=TIMESTAMP '2000-01-01') AS no FROM t">{});
    count(Q<"SELECT count(*) FILTER (WHERE quote_ident('hello')='hello') AS yes,count(*) FILTER (WHERE quote_literal('hello')='hello') AS no FROM t">{});
    if(!Q<"SELECT make_date($1,$2,$3) AS v">{}.execute(db.view(),{.p1=2024,.p2=2,.p3=29},[&](auto const& row){valid=valid && row.v==*ctdb::make_date(2024,2,29);}))return 2;
    if(!Q<"SELECT width_bucket($1,$2,$3,$4) AS v">{}.execute(db.view(),{.p1=ctdb::floating_value{5},.p2=ctdb::floating_value{0},.p3=ctdb::floating_value{10},.p4=5},[&](auto const& row){valid=valid && row.v==3;}))return 3;
    return !valid || allocation_probe::observed.cpp_allocations!=0 || allocation_probe::observed.c_allocations!=0;
}
