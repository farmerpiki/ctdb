#include <ctdb/query_api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"

using T=ctdb::sql::create_table<"CREATE TABLE float_math_rows(id BIGINT PRIMARY KEY, n NUMERIC, x DOUBLE PRECISION)">;
using C=ctdb::sql::catalog<T>;
static_assert(ctdb::detail::float_send(1.0f)==std::array<char,4>{char(0x3f),char(0x80),0,0});
static_assert(ctdb::decimal_value::nan()>ctdb::decimal_value(1));
static_assert(ctdb::decimal_value::nan()==ctdb::decimal_value::nan());

int main() {
    allocation_probe::scope allocations;
    ctdb::table<T::row_type,4> rows;
    require(rows.insert({1,ctdb::decimal_value::nan(),ctdb::floating_value(30)}));
    require(rows.insert({2,ctdb::decimal_value(2),ctdb::floating_value(90)}));
    auto const db=ctdb::sql::bind<C>(rows);
    using Q=ctdb::sql::query<"WITH f AS (SELECT id, float8send(x) AS b, n FROM float_math_rows) SELECT id, b, n FROM f ORDER BY id",C>;
    std::array<Q::workspace_type,4> work;std::size_t count{};
    require(Q{}.execute(db,[&](auto const& row){
        require(std::string_view(*row.b).size()==8);
        if(count==0)require(row.n->is_nan());
        ++count;
    },work));require(count==2);
    using Group=ctdb::sql::query<"SELECT sinh(1::FLOAT8) AS a, cosh(1::FLOAT8) AS b, sind(30) AS c, cosd(30) AS d",C>;
    require(Group{}.execute(db,[](auto const& row){require(row.a!=row.b && row.c==ctdb::floating_value(.5) && row.d!=row.c);}));
    using Promote=ctdb::sql::query<"SELECT 0 ^ 0 + 0 ^ 1 + 0 ^ 0.0 + 0 ^ 0.5 AS p, coalesce(NULL::FLOAT8, 2.5) AS c, CASE WHEN true THEN 2.5 ELSE 1::FLOAT8 END AS v",C>;
    require(Promote{}.execute(db,[](auto const& row){require(row.p==ctdb::floating_value(2) && row.c==ctdb::floating_value(2.5) && row.v==ctdb::floating_value(2.5));}));
    using MixedReal=ctdb::sql::query<"SELECT 1::REAL+1::INTEGER AS i, 1::REAL+1::NUMERIC AS n, 1::REAL+1::REAL AS r, CASE WHEN true THEN 1::REAL ELSE 1::NUMERIC END AS c, sign('NaN'::FLOAT8) AS s",C>;
    static_assert(std::same_as<decltype(MixedReal::result_type::i),ctdb::floating_value>);
    static_assert(std::same_as<decltype(MixedReal::result_type::n),ctdb::floating_value>);
    static_assert(std::same_as<decltype(MixedReal::result_type::r),ctdb::real_value>);
    static_assert(std::same_as<decltype(MixedReal::result_type::c),ctdb::real_value>);
    require(MixedReal{}.execute(db,[](auto const& row){require(row.i==ctdb::floating_value(2) && row.n==row.i && row.r==ctdb::real_value(2) && row.c==ctdb::real_value(1) && row.s==ctdb::floating_value(0));}));
    require(ctdb::detail::sine_degrees(-1e-17)<0);
    require(std::signbit(ctdb::detail::sine_degrees(-0.0)));
    require(!std::signbit(*ctdb::detail::float_math<ctdb::detail::float_operation::tand>(180)));
    require(!std::signbit(*ctdb::detail::float_math<ctdb::detail::float_operation::cotd>(270)));
    using N=ctdb::sql::query<"SELECT n+n AS a, sqrt(n) AS b, sign(n) AS c, n::FLOAT8 AS d FROM float_math_rows WHERE id=1",C>;
    require(N{}.execute(db,[](auto const& row){require(row.a->is_nan() && row.b->is_nan() && row.c->is_nan() && std::isnan(row.d->value));}));
    using Moments=ctdb::sql::query<"SELECT sum(n) AS s, var_pop(n) AS v, min(n) AS lo, max(n) AS hi FROM float_math_rows",C>;
    require(Moments{}.execute(db,[](auto const& row){require(row.s->is_nan() && row.v->is_nan() && *row.lo==ctdb::decimal_value(2) && row.hi->is_nan());}));
    using NanInteger=ctdb::sql::query<"SELECT n::BIGINT AS n FROM float_math_rows WHERE id=1",C>;
    auto const nan_integer=NanInteger{}.execute(db,[](auto const&){require(false);});
    require(!nan_integer && nan_integer.error()==ctdb::error::numeric_overflow);
    auto const invalid=ctdb::detail::float_math<ctdb::detail::float_operation::power>(-1,.5);
    require(!invalid && invalid.error()==ctdb::error::invalid_power_argument);
    require(ctdb::detail::float_math<ctdb::detail::float_operation::ln>(-1).error()==ctdb::error::invalid_log_argument);
    require(!ctdb::detail::float_math<ctdb::detail::float_operation::gamma>(-1000.5));
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
