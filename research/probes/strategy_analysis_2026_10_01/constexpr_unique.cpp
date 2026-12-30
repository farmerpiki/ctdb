#include <ctdb/api.hpp>
namespace ex=ctdb::execution;
using D=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER NOT NULL,b INTEGER NOT NULL,UNIQUE(a,b))">;
using R=D::row_type;
using C=ctdb::sql::catalog<D>;
using Q=ctdb::sql::query<"SELECT id FROM t WHERE a=$1 AND b=$2",C>;
struct Source{
 using row_type=R;
 R row{1,2,3};
 template<class F> constexpr bool for_each_while(F&& f) const{return f(row);}
 template<class F> constexpr void read_scope(F&& f) const{f();}
 template<std::meta::info... Fields,class F> constexpr bool with_unique(R const&,F&& f) const{f(row);return true;}
};
constexpr bool check(){Source s;auto rows=Q::access_strategy(s,{.p1=2,.p2=3});int n{};rows.for_each([&](auto const&){++n;});return n==1;}
static_assert(check());
