#include <ctdb/sql.hpp>
#include <cstdio>
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY)">;
using U=ctdb::sql::create_table<"CREATE TABLE u(uid INTEGER PRIMARY KEY)">;
using V=ctdb::sql::create_table<"CREATE TABLE v(vid INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T,U,V>;
template<class Row> struct Counted {
 using row_type=Row; using key_type=typename ctdb::table<Row,16>::key_type;
 ctdb::table<Row,16> table; mutable unsigned scans{},probes{},visited{};
 template<class F> bool for_each_while(F&& f) const {++scans; return table.for_each_while([&](auto const& r){++visited;return f(r);});}
 template<class F> bool with_key(key_type k,F&& f) const {++probes;return table.with_key(k,std::forward<F>(f));}
 template<class F> void read_scope(F&& f) const {table.read_scope(std::forward<F>(f));}
 void reset()const{scans=probes=visited=0;}
};
int main(){
 Counted<T::row_type> t;Counted<U::row_type> u;Counted<V::row_type> v;
 for(int i=0;i<10;++i){(void)t.table.insert({i});(void)u.table.insert({i});(void)v.table.insert({i});}
 auto db=ctdb::sql::bind<C>(t,u,v);
 using Q2=ctdb::sql::query<"SELECT t.id FROM t JOIN u ON t.id=u.uid",C>;
 using Q3=ctdb::sql::query<"SELECT t.id FROM t JOIN u ON t.id=u.uid JOIN v ON u.uid=v.vid",C>;
 unsigned rows=0;(void)Q2{}.execute(db,[&](auto const&){++rows;});
 std::printf("two rows=%u u scans=%u probes=%u visited=%u\n",rows,u.scans,u.probes,u.visited);
 t.reset();u.reset();v.reset();rows=0;(void)Q3{}.execute(db,[&](auto const&){++rows;});
 std::printf("three rows=%u u scans=%u probes=%u visited=%u v scans=%u probes=%u visited=%u\n",rows,u.scans,u.probes,u.visited,v.scans,v.probes,v.visited);
 using Union=ctdb::sql::query<"SELECT id FROM t UNION ALL SELECT uid FROM u LIMIT 1",C>;
 std::array<Union::workspace_type,1> union_work;rows=0;
 auto union_result=Union{}.execute(db,[&](auto const&){++rows;},union_work);
 std::printf("union limit1 success=%d rows=%u workspace_error=%d\n",bool(union_result),rows,!union_result && union_result.error()==ctdb::error::workspace_exhausted);
 using Derived=ctdb::sql::query<"SELECT id FROM (SELECT id FROM t) d WHERE id=$1",C>;
 std::array<Derived::workspace_type,16> derived_work;t.reset();rows=0;
 auto derived_result=Derived{}.execute(db,{.p1=3},[&](auto const&){++rows;},derived_work);
 std::printf("derived rows=%u visited=%u probes=%u success=%d\n",rows,t.visited,t.probes,bool(derived_result));
 using Direct=ctdb::sql::query<"SELECT id FROM t WHERE id=$1",C>;
 t.reset();rows=0;(void)Direct{}.execute(db,{.p1=3},[&](auto const&){++rows;});
 std::printf("direct rows=%u visited=%u probes=%u\n",rows,t.visited,t.probes);
}
