#include <ctdb/sql.hpp>
#include <cstdio>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T>;
struct Counted {
 using row_type=T::row_type;using key_type=ctdb::table<row_type,16>::key_type;
 ctdb::table<row_type,16> table; mutable unsigned scans{},visited{};
 template<class F> bool for_each_while(F&& f) const {++scans;return table.for_each_while([&](auto const& r){++visited;return f(r);});}
 template<class F> bool with_key(key_type k,F&& f) const {return table.with_key(k,std::forward<F>(f));}
 template<class F> void read_scope(F&& f) const {table.read_scope(std::forward<F>(f));}
};
template<class Q>void check(int depth,Counted& t){auto db=ctdb::sql::bind<C>(t);t.scans=t.visited=0;unsigned count{};auto result=Q{}.execute(db,[&](auto const&){++count;});std::printf("depth=%d scans=%u visited=%u outputs=%u success=%d workspace=%d\n",depth,t.scans,t.visited,count,bool(result),Q::needs_workspace);}
int main(){Counted t;for(int i=0;i<10;++i)(void)t.table.insert({i});
check<ctdb::sql::query<"SELECT id+1 AS n FROM t",C>>(0,t);
check<ctdb::sql::query<"SELECT n FROM (SELECT id+1 AS n FROM t) d",C>>(1,t);
check<ctdb::sql::query<"SELECT n FROM (SELECT n FROM (SELECT id+1 AS n FROM t) d) d",C>>(2,t);
check<ctdb::sql::query<"SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT id+1 AS n FROM t) d) d) d",C>>(3,t);
check<ctdb::sql::query<"SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT id+1 AS n FROM t) d) d) d) d",C>>(4,t);
check<ctdb::sql::query<"SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT id+1 AS n FROM t) d) d) d) d) d",C>>(5,t);
check<ctdb::sql::query<"SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT n FROM (SELECT id+1 AS n FROM t) d) d) d) d) d) d",C>>(6,t);
}
