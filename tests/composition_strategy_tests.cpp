#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER NOT NULL,name TEXT NOT NULL UNIQUE, UNIQUE(id,n))",32>;
using U=ctdb::sql::create_table<"CREATE TABLE u(uid INTEGER PRIMARY KEY,n INTEGER NOT NULL,name TEXT NOT NULL UNIQUE, UNIQUE(uid,n))",32>;
using V=ctdb::sql::create_table<"CREATE TABLE v(vid INTEGER PRIMARY KEY,n INTEGER NOT NULL,name TEXT NOT NULL UNIQUE, UNIQUE(vid,n))",32>;
using C=ctdb::sql::catalog<T,U,V>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<class Row>struct observed:ctdb::table<Row,16> {
    using base=ctdb::table<Row,16>;
    using typename base::key_type;
    mutable unsigned scans{},visits{},keys{},uniques{};
    void reset()const {scans=visits=keys=uniques=0;}
    template<class F>bool for_each_while(F&& f)const {++scans;return base::for_each_while([&](auto const& row){++visits;return std::invoke(f,row);});}
    template<class F>bool with_key(key_type key,F&& f)const requires(ctdb::detail::keyed<Row>) {++keys;return base::with_key(key,std::forward<F>(f));}
    template<std::meta::info... Fields,class F>bool with_unique(Row const& probe,F&& f)const
        requires(ctdb::detail::complete_unique_key<Row,Fields...>()) {
        ++uniques;return base::template with_unique<Fields...>(probe,std::forward<F>(f));
    }
};
// Metadata is insufficient: an indexless source must preserve duplicates.
template<class Row>struct repeated {
    using row_type=Row;
    Row row;
    template<class F>bool for_each_while(F&& f)const {return f(row) && f(row);}
    template<class F>void read_scope(F&& f)const {std::invoke(f);}
};
using Point=Q<"SELECT k FROM (SELECT id AS k FROM t) d WHERE k=$1">;
using Nested=Q<"SELECT k FROM (SELECT id AS k FROM (SELECT id FROM t) a) b WHERE k=$1">;
using Named=Q<"WITH a(k,n,name) AS (SELECT id,n,name FROM t), b AS (SELECT * FROM a) SELECT k FROM b WHERE k=$1">;
using Unique=Q<"SELECT k FROM (SELECT id AS k,name FROM (SELECT id,name FROM t) a) b WHERE name=$1">;
using Composite=Q<"SELECT k FROM (SELECT id AS k,n FROM (SELECT id,n FROM t) a) b WHERE k=$1 AND n=$2">;
using Stream=Q<"SELECT id FROM t UNION ALL SELECT uid FROM u LIMIT 1">;
static_assert(!Point::needs_workspace && !Nested::needs_workspace && !Named::needs_workspace && !Unique::needs_workspace && !Stream::needs_workspace);
static_assert(Point::materialization==ctdb::sql::detail::materialization_reason::none);
int main() {
    observed<T::row_type> t;observed<U::row_type> u;observed<V::row_type> v;
    constexpr std::array<std::string_view,10> names{"a","b","c","d","e","f","g","h","i","j"};
    for(int i=0;i<10;++i){require(t.insert({i,i,names[i]}));require(u.insert({i,i,names[i]}));require(v.insert({i,i,names[i]}));}
    auto db=ctdb::sql::bind<C>(t,u,v);
    allocation_probe::scope allocations;
    auto point=[&]<class Query>(typename Query::parameters params) {
        t.reset();unsigned count{};
        require(Query{}.execute(db,params,[&](auto const& row){require(row.k==3);++count;}));
        require(count==1 && t.keys==1 && t.scans==0 && t.visits==0);
    };
    point.template operator()<Point>({.p1=3});
    point.template operator()<Nested>({.p1=3});
    point.template operator()<Named>({.p1=3});
    point.template operator()<Composite>({.p1=3,.p2=3});
    t.reset();unsigned count{};
    require(Unique{}.execute(db,{.p1="d"},[&](auto const& row){require(row.k==3);++count;}));
    require(count==1 && t.uniques==1 && t.scans==0 && t.visits==0);
    using Pair=ctdb::sql::create_table<"CREATE TABLE pairs(a INTEGER NOT NULL,b INTEGER NOT NULL,UNIQUE(a,b))">;
    using PairCatalog=ctdb::sql::catalog<Pair>;
    observed<Pair::row_type> pairs;require(pairs.insert({3,7}));require(pairs.insert({3,8}));
    auto pair_db=ctdb::sql::bind<PairCatalog>(pairs);
    using PairQuery=ctdb::sql::query<"WITH p(x,y) AS (SELECT a,b FROM pairs) SELECT y FROM (SELECT x,y FROM p) d WHERE x=$1 AND y=$2",PairCatalog>;
    count=0;require(PairQuery{}.execute(pair_db,{.p1=3,.p2=7},[&](auto const& row){require(row.y==7);++count;}));
    require(count==1 && pairs.uniques==1 && pairs.visits==0);
    using Partial=ctdb::sql::query<"SELECT x FROM (SELECT a AS x FROM pairs) d WHERE x=$1",PairCatalog>;
    pairs.reset();count=0;require(Partial{}.execute(pair_db,{.p1=3},[&](auto const&){++count;}));
    require(count==2 && pairs.uniques==0 && pairs.visits==2);
    // Every join leaf retains its native index; explicit ordering is the
    // terminal barrier, not a reason to rescan intermediate relations.
    using Join=Q<"SELECT t.id FROM t JOIN u ON t.id=u.uid JOIN v ON u.uid=v.vid ORDER BY t.id">;
    std::array<Join::workspace_type,10> join_work;t.reset();u.reset();v.reset();count=0;
    require(Join{}.execute(db,[&](auto const& row){require(row.id==static_cast<int>(count++));},join_work));
    require(count==10 && u.keys==10 && v.keys==10 && u.visits==0 && v.visits==0);
    using Comma=Q<"SELECT t.id FROM t,u,v WHERE t.id=u.uid AND u.uid=v.vid">;
    t.reset();u.reset();v.reset();count=0;
    require(Comma{}.execute(db,[&](auto const&){++count;}));
    require(count==10 && u.keys==10 && v.keys==10 && u.visits==0 && v.visits==0);
    // A future relation cannot supply a key before its row is bound.
    using Future=Q<"SELECT t.id FROM t,u,v WHERE t.id=v.vid AND u.uid=v.vid">;
    t.reset();u.reset();v.reset();count=0;
    require(Future{}.execute(db,[&](auto const&){++count;}));
    require(count==10 && u.keys==0 && u.visits==100 && v.keys==100 && v.visits==0);
    using UniqueJoin=Q<"SELECT t.id FROM t JOIN u ON t.name=u.name JOIN v ON u.name=v.name">;
    t.reset();u.reset();v.reset();count=0;
    require(UniqueJoin{}.execute(db,[&](auto const&){++count;}));
    require(count==10 && u.uniques==10 && v.uniques==10 && u.visits==0 && v.visits==0);
    using DerivedJoin=Q<"SELECT t.id FROM t JOIN (SELECT uid FROM u) d ON t.id=d.uid JOIN (SELECT vid FROM v) e ON d.uid=e.vid">;
    t.reset();u.reset();v.reset();count=0;
    require(DerivedJoin{}.execute(db,[&](auto const&){++count;}));
    require(count==10 && u.keys==10 && v.keys==10 && u.visits==0 && v.visits==0);
    t.reset();u.reset();count=0;
    require(Stream{}.execute(db,[&](auto const&){++count;}));
    require(count==1 && t.visits==1 && u.visits==0 && u.scans==0);
    using Page=Q<"SELECT id FROM t UNION ALL SELECT uid FROM u OFFSET 9 LIMIT 2">;
    t.reset();u.reset();count=0;
    require(Page{}.execute(db,[&](auto const& row){require(row.id==(count++?0:9));}));
    require(count==2 && t.visits==10 && u.visits==1);
    // Reused CTEs retain their scan cache instead of re-running their child.
    using Reuse=Q<"WITH a AS (SELECT id FROM t) SELECT l.id FROM a l CROSS JOIN a r">;
    static_assert(Reuse::materialization==ctdb::sql::detail::materialization_reason::reused_source);
    std::array<Reuse::workspace_type,10> reuse_work;t.reset();count=0;
    require(Reuse{}.execute(db,[&](auto const&){++count;},reuse_work));
    require(count==100 && t.visits==10);
    using ReuseKey=Q<"WITH a AS (SELECT id FROM t) SELECT l.id FROM a l JOIN a r ON l.id=r.id">;
    std::array<ReuseKey::workspace_type,10> reuse_key_work;t.reset();count=0;
    require(ReuseKey{}.execute(db,[&](auto const&){++count;},reuse_key_work));
    require(count==10 && t.visits==10 && t.keys==10);
    // Pagination barriers cannot be crossed by point access.
    using Barrier=Q<"SELECT id FROM (SELECT id FROM t LIMIT 2) d WHERE id=3">;
    t.reset();count=0;require(Barrier{}.execute(db,[&](auto const&){++count;}));
    require(count==0 && t.keys==0 && t.visits==2);
    repeated<T::row_type> duplicates{{3,3,"d"}};
    auto indexless=ctdb::sql::bind<C>(duplicates,u,v);count=0;
    require(Nested{}.execute(indexless,{.p1=3},[&](auto const&){++count;}));require(count==2);
    using Error=Q<"SELECT id FROM t UNION ALL SELECT 1/$1 AS id LIMIT 1">;
    count=0;auto failed=Error{}.execute(db,{.p1=0},[&](auto const&){++count;});
    require(!failed && failed.error()==ctdb::error::division_by_zero && count==0);
    using Owned=Q<"SELECT upper(name) AS s FROM t UNION ALL SELECT upper(name) AS s FROM u ORDER BY s">;
    static_assert(Owned::materialization==ctdb::sql::detail::materialization_reason::payload_lifetime);
    std::array<Owned::workspace_type,20> owned;count=0;
    require(Owned{}.execute(db,[&](auto const& row){require(std::string_view(row.s).size()==1 && std::string_view(row.s).front()==static_cast<char>('A'+count++/2));},owned));
    require(count==20);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
