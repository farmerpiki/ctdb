#include <ctdb/query_api.hpp>
#include <ctdb/memory_api.hpp>
#include "allocation_probe.hpp"

using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL,ctdb::date_order Order>using Configured=ctdb::sql::configured_query<SQL,C,Order>;
static_assert(ctdb::detail::date_input("January 8, 1999")==ctdb::detail::date_input("1999-01-08"));
static_assert(!ctdb::detail::date_input("J-2147483648"));
static_assert(ctdb::detail::date_input("1999-08-Jan").error()==ctdb::error::invalid_datetime_format);
static_assert(ctdb::detail::date_input("99 Jan 08").error()==ctdb::error::invalid_datetime_format);
static_assert(ctdb::detail::date_input("99-Jan-08").error()==ctdb::error::datetime_overflow);
static_assert(ctdb::detail::date_input("19990108")==ctdb::detail::date_input("1999-01-08"));
static_assert(ctdb::detail::date_input("J2451187")==ctdb::detail::date_input("1999-01-08"));
static_assert(ctdb::detail::date_input("1999.008")==ctdb::detail::date_input("1999-01-08"));
static_assert(ctdb::detail::date_input("8 January 99 BC")==ctdb::detail::date_input("0099-01-08 BC"));
static_assert(ctdb::detail::date_input("4714-11-24 BC"));
static_assert(!ctdb::detail::date_input("4714-11-23 BC"));
static_assert(!ctdb::detail::date_input("5874898-01-01"));
static_assert(ctdb::date_value::infinity().finite()==false);
static_assert(ctdb::date_value::infinity()>ctdb::date_value{});
static_assert(ctdb::date_value::infinity(true)<ctdb::date_value{});
static_assert(Q<"SELECT CURRENT_DATE AS d">::parameter_count==0);
static_assert(Q<"SELECT CURRENT_DATE AS d">::needs_statement_date);
static_assert(!Q<"SELECT 1 AS d">::needs_statement_date);
int main() {
    ctdb::database<C,4> db;
    if(!db.insert<"t">({1}) || !db.insert<"t">({2}))return 1;
    bool valid=true;
    allocation_probe::scope allocations;
    // A supplied statement clock survives borrowed derived sources and set operands.
    using Clock=Q<"SELECT CURRENT_DATE AS today,DATE 'yesterday' AS yesterday,DATE 'tomorrow' AS tomorrow FROM t ORDER BY id">;
    static_assert(Clock::requires_checked_execution);
    std::array<Clock::workspace_type,4> scratch;
    if(!Clock{}.execute(db.view(),{.ctdb_statement_date=ctdb::date_value{0}},[&](auto const& row){valid&=row.today.days==0 && row.yesterday.days==-1 && row.tomorrow.days==1;},scratch))return 2;
    bool emitted=false;
    auto invalid_clock=Clock{}.execute(db.view(),{.ctdb_statement_date=ctdb::date_value::infinity()},[&](auto const&){emitted=true;},scratch);
    auto const last_date=*ctdb::detail::date_input("5874897-12-31");
    auto overflowing_clock=Clock{}.execute(db.view(),{.ctdb_statement_date=last_date},[&](auto const&){emitted=true;},scratch);
    if(invalid_clock || invalid_clock.error()!=ctdb::error::datetime_overflow)return 10;
    if(overflowing_clock || overflowing_clock.error()!=ctdb::error::datetime_overflow)return 11;
    if(emitted)return 12;
    using Derived=Q<"SELECT d FROM (SELECT CURRENT_DATE AS d FROM t) s WHERE d=DATE '2000-01-01'">;
    int found{};
    if(!Derived{}.execute(db.view(),{.ctdb_statement_date=ctdb::date_value{0}},[&](auto const&){++found;}))return 3;
    if(found!=2)return 4;
    using Set=Q<"SELECT CURRENT_DATE AS d UNION ALL SELECT DATE 'tomorrow' AS d">;
    std::array<Set::workspace_type,4> set_work;
    int at{};
    if(!Set{}.execute(db.view(),{.ctdb_statement_date=ctdb::date_value{0}},[&](auto const& row){valid&=row.d.days==at++;},set_work))return 5;
    if(at!=2)return 6;
    auto date=[&](auto query,std::string_view expected) {
        if(!query.execute(db.view(),[&](auto const& row){valid&=ctdb::format_date(row.d).view()==expected;}))valid=false;
    };
    date(Configured<"SELECT DATE '01/02/03' AS d",ctdb::date_order::ymd>{},"2001-02-03");
    date(Configured<"SELECT DATE '01/02/03' AS d",ctdb::date_order::dmy>{},"2003-02-01");
    date(Configured<"SELECT DATE '01/02/03' AS d",ctdb::date_order::mdy>{},"2003-01-02");
    date(Configured<"WITH dates AS (SELECT DATE '01/02/03' AS d) SELECT d FROM dates",ctdb::date_order::dmy>{},"2003-02-01");
    auto const inf=ctdb::decimal_value::infinity(),ninf=ctdb::decimal_value::infinity(true),nan=ctdb::decimal_value::nan();
    ctdb::decimal_value result;
    valid&=ctdb::decimal_value::add(inf,ninf,result) && result.is_nan();
    valid&=ctdb::decimal_value::subtract(inf,ninf,result) && result==inf;
    valid&=ctdb::decimal_value::multiply(inf,ctdb::decimal_value{},result) && result.is_nan();
    valid&=*ctdb::decimal_value::divide(inf,inf)==nan;
    valid&=*ctdb::decimal_value::divide(ctdb::decimal_value{4},inf)==ctdb::decimal_value{};
    valid&=*ctdb::decimal_value::integral_quotient(inf,ctdb::decimal_value{-2})==ninf;
    valid&=inf>ctdb::decimal_value{1} && ninf<ctdb::decimal_value{-1} && nan>inf;
    valid&=!inf.rounded<std::int64_t>() && !ninf.square_root();
    valid&=ctdb::decimal_value::parse("-InFiNiTy")==ninf;
    using InfinityParts=Q<"SELECT EXTRACT(DAY FROM TIMESTAMP 'infinity') AS day,EXTRACT(YEAR FROM TIMESTAMP '-infinity') AS year,isfinite(TIMESTAMP 'infinity') AS finite">;
    if(!InfinityParts{}.execute(db.view(),[&](auto const& row){valid&=!row.day && row.year==ctdb::decimal_value::infinity(true) && !row.finite;}))return 8;
    using InfinityMoments=Q<"SELECT sum('Infinity'::NUMERIC) AS sum,avg('Infinity'::NUMERIC) AS avg,var_pop('Infinity'::NUMERIC) AS var FROM t">;
    if(!InfinityMoments{}.execute(db.view(),[&](auto const& row){valid&=row.sum==inf && row.avg==inf && row.var && row.var->is_nan();}))return 9;
    if(!Q<"SELECT make_time(23,59,59.9999999) AS d">{}.execute(db.view(),[&](auto const& row){valid&=ctdb::format_time(row.d).view()=="24:00:00";}))return 7;
    return !valid || allocation_probe::observed.cpp_allocations!=0 || allocation_probe::observed.c_allocations!=0;
}
