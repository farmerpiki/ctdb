#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::print(stderr, "composition line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,flag BOOLEAN,label TEXT)",32>;
using Required=ctdb::sql::create_table<"CREATE TABLE required(id INTEGER PRIMARY KEY,n INTEGER NOT NULL)">;
using C=ctdb::sql::catalog<T,Required>;
template<ctdb::sql::fixed_string S>using Q=ctdb::sql::query<S,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
static_assert(ctdb::sql::detail::parameter_name(128).view()=="p128");
static_assert([] consteval {
    ctdb::sql::detail::plan p;p.output_count=60;
    for(std::size_t i=0;i<60;++i)p.outputs[i].identifier=ctdb::sql::detail::indexed_name("ctdb_internal_",60+i);
    return ctdb::sql::detail::hidden_name(p).view()=="ctdb_internal_120";
}());
using DB=ctdb::database<C,8,8>;
using WAL=ctdb::transactional_database<C,8192,8,8>;
template<class Engine>void seed(Engine& db) {
    CHECK(db.template insert<"t">({1,{}, {},"a"}));CHECK(db.template insert<"t">({2,4,true,"b"}));CHECK(db.template insert<"t">({3,6,false,"a"}));
}
template<class Query,class View,class Action>void run(View const& db,Action action,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,16> scratch;
    CHECK(Query{}.execute(db,params,action,scratch));
}
template<class Engine>void queries(Engine const& db) {
    using A=Q<"SELECT COALESCE(n,0)+1 AS v,n>2 AS flag FROM t WHERE COALESCE(n,0)+1>2 ORDER BY v">;
    int count{};run<A>(db.view(),[&](auto r){CHECK(r.v==(count?7:5) && r.flag==true);++count;});CHECK(count==2);
    using B=Q<"SELECT SUM(COALESCE(n,0)+1) AS total,BOOL_AND(n>0) AS positive,COUNT(NULLIF(n,4)) AS n FROM t">;
    run<B>(db.view(),[](auto r){CHECK(r.total==13 && r.positive==true && r.n==1);});
    using Reused=Q<"SELECT COALESCE(SUM(n),0)+COALESCE(SUM(n),0) AS v FROM t">;
    static_assert(Reused::plan.reduction_count==1);
    run<Reused>(db.view(),[](auto r){CHECK(r.v==20);});
    using D=Q<"SELECT COALESCE(SUM(COALESCE(n,0)+1),0)+COUNT(*) AS total FROM t HAVING COALESCE(SUM(n),0)>1">;
    run<D>(db.view(),[](auto r){CHECK(r.total==16);});
    using G=Q<"SELECT COALESCE(flag,false) AS active,COALESCE(SUM(n),0)+1 AS total FROM t GROUP BY COALESCE(flag,false) HAVING COALESCE(SUM(n),0)>0 ORDER BY COALESCE(flag,false)">;
    count=0;run<G>(db.view(),[&](auto r){CHECK(r.total==(r.active?5:7));++count;});CHECK(count==2);
    using H=Q<"SELECT flag,CASE WHEN COUNT(*)>1 THEN COALESCE(SUM(n),0) ELSE COUNT(*)+9 END AS result FROM t GROUP BY flag ORDER BY flag NULLS FIRST">;
    run<H>(db.view(),[](auto r){CHECK(r.result==10);} );
    using F=Q<"SELECT SUM(CASE WHEN n>4 THEN n+1 ELSE 0 END) FILTER(WHERE COALESCE(flag,false)=false) AS total FROM t">;
    run<F>(db.view(),[](auto r){CHECK(r.total==7);});
    using HiddenGroup=Q<"SELECT COALESCE(n,0)+1 AS v FROM t GROUP BY n ORDER BY COALESCE(n,0)+2">;
    count=0;run<HiddenGroup>(db.view(),[&](auto r){constexpr std::array expected{1,5,7};CHECK(r.v==expected[count++]);});CHECK(count==3);
    using HiddenOrder=Q<"SELECT id FROM t ORDER BY COALESCE(n,0)+1 DESC">;
    static_assert(ctdb::detail::members<HiddenOrder::result_type>().size()==1);
    count=0;run<HiddenOrder>(db.view(),[&](auto r){CHECK(r.id==3-count++);});CHECK(count==3);
    using NumericOrder=Q<"SELECT id FROM t ORDER BY 1+COALESCE(n,0) DESC">;
    count=0;run<NumericOrder>(db.view(),[&](auto r){CHECK(r.id==3-count++);});CHECK(count==3);
    using HiddenSum=Q<"SELECT flag FROM t GROUP BY flag HAVING SUM(n)>0">;
    count=0;run<HiddenSum>(db.view(),[&](auto){++count;});CHECK(count==2);
    using DifferentFilters=Q<"SELECT COUNT(*) FILTER(WHERE id=1) AS n FROM t HAVING COUNT(*) FILTER(WHERE id=2)>0">;
    run<DifferentFilters>(db.view(),[](auto r){CHECK(r.n==1);});
    using DistinctGroups=Q<"SELECT DISTINCT 1 AS v FROM t GROUP BY flag">;
    count=0;run<DistinctGroups>(db.view(),[&](auto r){CHECK(r.v==1);++count;});CHECK(count==1);
    using DistinctAggregate=Q<"SELECT DISTINCT COALESCE(SUM(n),0) AS v FROM t GROUP BY flag ORDER BY COALESCE(SUM(n),0)">;
    count=0;run<DistinctAggregate>(db.view(),[&](auto r){constexpr std::array expected{0,4,6};CHECK(r.v==expected[count++]);});CHECK(count==3);
    using N=Q<"SELECT 7 AS constant,COALESCE(SUM(n),0)+COUNT(*) AS total,NOT (SUM(n)>0) AS missing FROM t WHERE false">;
    count=0;run<N>(db.view(),[&](auto r){CHECK(r.constant==7 && r.total==0 && !r.missing);++count;});CHECK(count==1);
    using J=Q<"SELECT a.id,COALESCE(a.n,0)+COALESCE(b.n,0) AS total FROM t a JOIN t b ON a.id=b.id AND COALESCE(b.n,0)>2 ORDER BY a.id">;
    static_assert(J::uses_primary_key_join);count=0;run<J>(db.view(),[&](auto r){CHECK(r.total==r.id*4);++count;});CHECK(count==2);
    using GeneralJoin=Q<"SELECT a.id FROM t a JOIN t b ON COALESCE(a.n,0)+1=COALESCE(b.n,0)+1 AND a.id=1">;
    count=0;run<GeneralJoin>(db.view(),[&](auto r){CHECK(r.id==1);++count;});CHECK(count==1);
    using P=Q<"SELECT $1 AS v,COALESCE($1,n)+1 AS next FROM t WHERE id=$2 AND n=$1">;
    static_assert(std::same_as<decltype(P::parameters::p1),std::optional<int>>);
    count=0;run<P>(db.view(),[&](auto r){CHECK(r.v==4 && r.next==5);++count;},{4,2});CHECK(count==1);
    run<P>(db.view(),[](auto){CHECK(false);},{std::nullopt,2});
    using WiderParent=Q<"SELECT COALESCE($1,2147483648) AS value FROM t WHERE n=$1">;
    static_assert(std::same_as<decltype(WiderParent::parameters::p1),std::optional<std::int32_t>>);
    static_assert(std::same_as<decltype(WiderParent::result_type::value),std::int64_t>);
    count=0;run<WiderParent>(db.view(),[&](auto r){CHECK(r.value==4);++count;},{4});CHECK(count==1);
    using Text=Q<"SELECT id FROM t WHERE COALESCE(label,'') LIKE CASE WHEN id=2 THEN 'b' ELSE label END ORDER BY id">;
    count=0;run<Text>(db.view(),[&](auto){++count;});CHECK(count==3);
    using ParamCase=Q<"SELECT CASE WHEN $1>0 THEN $1+1 ELSE 0 END AS v FROM t WHERE id=1">;
    run<ParamCase>(db.view(),[](auto r){CHECK(r.v==3);},{2});
    using LimitOnly=Q<"SELECT id FROM t LIMIT $1">;
    static_assert(ctdb::detail::members<LimitOnly::parameters>().size()==1);
    using Pagination=Q<"SELECT id FROM t WHERE flag=$2 ORDER BY id LIMIT $1 OFFSET $3">;
    static_assert(ctdb::detail::members<Pagination::parameters>().size()==3);
    static_assert(std::same_as<decltype(Pagination::parameters::p2),std::optional<bool>>);
    count=0;run<Pagination>(db.view(),[&](auto r){CHECK(r.id==2);++count;},{1,true,0});CHECK(count==1);
    count=0;run<Pagination>(db.view(),[&](auto r){CHECK(r.id==2);++count;},{std::nullopt,true,std::nullopt});CHECK(count==1);
    run<Pagination>(db.view(),[](auto){CHECK(false);},{1,std::nullopt,0});
    using Reordered=Q<"SELECT id FROM t WHERE flag=$1 ORDER BY id LIMIT $3 OFFSET $2">;
    count=0;run<Reordered>(db.view(),[&](auto r){CHECK(r.id==3);++count;},{false,0,1});CHECK(count==1);
    using OffsetOnly=Q<"SELECT id FROM t ORDER BY id OFFSET $1">;
    static_assert(ctdb::detail::members<OffsetOnly::parameters>().size()==1);
    count=0;run<OffsetOnly>(db.view(),[&](auto r){CHECK(r.id==3);++count;},{2});CHECK(count==1);
    using Deep=Q<"SELECT (((((COALESCE(n,0)+1)*2)+3)*4)-5)*6 AS v FROM t WHERE (((COALESCE(n,0)+1)*2)+3)>0 ORDER BY id">;
    count=0;run<Deep>(db.view(),[&](auto r){constexpr std::array expected{90,282,378};CHECK(r.v==expected[count++]);});CHECK(count==3);

    using WideRight=Q<"SELECT id FROM t WHERE n<2147483648 ORDER BY id">;
    using WideLeft=Q<"SELECT id FROM t WHERE 2147483648>n ORDER BY id">;
    count=0;run<WideRight>(db.view(),[&](auto r){CHECK(r.id==2+count++);});CHECK(count==2);
    count=0;run<WideLeft>(db.view(),[&](auto r){CHECK(r.id==2+count++);});CHECK(count==2);
    using WideRange=Q<"SELECT id FROM t WHERE n BETWEEN -2147483649 AND 2147483648 ORDER BY id">;
    count=0;run<WideRange>(db.view(),[&](auto r){CHECK(r.id==2+count++);});CHECK(count==2);
    using WideIn=Q<"SELECT id FROM t WHERE n IN (4294967300,4) ORDER BY id">;
    count=0;run<WideIn>(db.view(),[&](auto r){CHECK(r.id==2);++count;});CHECK(count==1);
    using WideKey=Q<"SELECT id FROM t WHERE id=4294967297">;
    static_assert(WideKey::uses_primary_key_lookup);
    run<WideKey>(db.view(),[](auto){CHECK(false);});
    using WideKeyOr=Q<"SELECT id FROM t WHERE id=4294967297 OR id=1">;
    count=0;run<WideKeyOr>(db.view(),[&](auto r){CHECK(r.id==1);++count;});CHECK(count==1);
    using WideParameter=Q<"SELECT $1 AS value FROM t WHERE $1<2147483648 AND id=1">;
    static_assert(std::same_as<decltype(WideParameter::parameters::p1),std::optional<std::int64_t>>);
    count=0;run<WideParameter>(db.view(),[&](auto r){CHECK(r.value==2147483647);++count;},{2147483647});CHECK(count==1);

}
void failures(DB& db) {
    using Overflow=Q<"SELECT COALESCE(n,0)+$1 AS v FROM t">;
    auto result=Overflow{}.execute(db.view(),{INT32_MAX},[](auto){CHECK(false);});CHECK(!result && result.error()==ctdb::error::numeric_overflow);
    using Lazy=Q<"SELECT CASE WHEN id>0 THEN 7 ELSE COALESCE(n,0)+2147483647 END AS v FROM t">;
    run<Lazy>(db.view(),[](auto r){CHECK(r.v==7);});
    using Where=Q<"SELECT id FROM t WHERE COALESCE(n,0)+2147483647>0">;
    result=Where{}.execute(db.view(),[](auto){CHECK(false);});CHECK(!result && result.error()==ctdb::error::numeric_overflow);
    using Intrinsic=Q<"SELECT COALESCE(n+2147483647,9223372036854775807) AS v FROM t">;
    result=Intrinsic{}.execute(db.view(),[](auto){CHECK(false);});CHECK(!result && result.error()==ctdb::error::numeric_overflow);
    using Filter=Q<"SELECT SUM(n+2147483647) FILTER(WHERE false) AS total FROM t">;
    run<Filter>(db.view(),[](auto r){CHECK(!r.total);});
    using GroupOverflow=Q<"SELECT flag,COALESCE(SUM(n),0)+9223372036854775807 AS total FROM t GROUP BY flag">;
    std::array<GroupOverflow::workspace_type,8> scratch;
    result=GroupOverflow{}.execute(db.view(),[](auto){CHECK(false);},scratch);CHECK(!result && result.error()==ctdb::error::numeric_overflow);
    using BadPattern=Q<"SELECT id FROM t WHERE COALESCE(label,'') LIKE COALESCE($1,'a')">;
    result=BadPattern{}.execute(db.view(),{"bad\\"},[](auto){CHECK(false);});CHECK(!result && result.error()==ctdb::error::invalid_pattern);
    using LazyBoolean=Q<"SELECT COALESCE(true,label LIKE $1) AS v FROM t">;
    run<LazyBoolean>(db.view(),[](auto r){CHECK(r.v);},{"bad\\"});
    using NullableLimit=Q<"SELECT id FROM t ORDER BY id LIMIT $1 OFFSET $2">;
    int count{};run<NullableLimit>(db.view(),[&](auto){++count;},{std::nullopt,std::nullopt});CHECK(count==3);
}
void mutations(char const* path) {
    WAL db;CHECK(db.create(path));CHECK(db.begin());seed(db);CHECK(db.insert<"required">({1,10}));CHECK(db.commit());queries(db);
    using Update=S<"UPDATE t SET n=COALESCE(n,0)+1 WHERE COALESCE(n,0)<2 RETURNING n+1 AS v,n>0 AS ok">;
    Update::workspace<8> update;CHECK(Update{}.execute(db,{},update,[](auto r){CHECK(r.v==2 && r.ok==true);}));
    using Values=S<"INSERT INTO t(id,n) VALUES(4,CASE WHEN $1 IS NULL THEN 0 WHEN $1>0 THEN $1*2+1 ELSE 0 END) RETURNING n">;
    Values::workspace<8> values;CHECK(Values{}.execute(db,{2},values,[](auto r){CHECK(r.n==5);}));
    using Upsert=S<"INSERT INTO t(id,n) VALUES(4,3) ON CONFLICT(id) DO UPDATE SET n=COALESCE(t.n,0)+COALESCE(excluded.n,0)*2 RETURNING n">;
    Upsert::workspace<8> upsert;CHECK(Upsert{}.execute(db,{},upsert,[](auto r){CHECK(r.n==11);}));
    using CTE=S<"WITH totals AS(SELECT id,COALESCE(SUM(n),0) AS n FROM t GROUP BY id HAVING SUM(n)>0) SELECT id,n+1 AS n FROM totals ORDER BY id">;
    CTE::workspace<8> cte;int count{};CHECK(CTE{}.execute(db,{},cte,[&](auto r){constexpr std::array expected{2,5,7,12};CHECK(r.n==expected[count++]);}));CHECK(count==4);
    using Shared=S<"UPDATE required SET n=n+$1 WHERE id=$1 RETURNING n">;
    Shared::workspace<8> shared;CHECK(Shared{}.execute(db,{1},shared,[](auto r){CHECK(r.n==11);}));
    CHECK(Shared{}.execute(db,{std::nullopt},shared,[](auto){CHECK(false);}));
    using NullSet=S<"UPDATE required SET n=n+$1 RETURNING *">;
    NullSet::workspace<8> nullset;auto bad=NullSet{}.execute(db,{std::nullopt},nullset,[](auto){CHECK(false);});CHECK(!bad && bad.error().record==ctdb::error::not_null_violation);
    using NullLiteral=S<"UPDATE required SET n=NULL RETURNING *">;
    NullLiteral::workspace<8> null_literal;bad=NullLiteral{}.execute(db,{},null_literal,[](auto){CHECK(false);});CHECK(!bad && bad.error().record==ctdb::error::not_null_violation);
    using NullableInsert=S<"INSERT INTO required SELECT id,n FROM t WHERE id=2 RETURNING *">;
    NullableInsert::workspace<8> insert;CHECK(NullableInsert{}.execute(db,{},insert,[](auto r){CHECK(r.id==2 && r.n==4);}));
    using Atomic=S<"UPDATE t SET n=COALESCE(n,0)+1 RETURNING n+2147483647 AS overflow">;
    Atomic::workspace<8> atomic;bad=Atomic{}.execute(db,{},atomic,[](auto){CHECK(false);});CHECK(!bad && bad.error().record==ctdb::error::numeric_overflow);
    CHECK(db.get_table<"t">().with_key(1,[](auto r){CHECK(r.n==1);}));
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));CHECK(db.get_table<"required">().with_key(1,[](auto r){CHECK(r.n==11);}));CHECK(db.close());
}
int main() {
    char dir[]="/dev/shm/ctdb-composition-XXXXXX";CHECK(::mkdtemp(dir));
    std::array<char,256> path{};CHECK(ctdb::detail::disk::c_string(path, {dir, "/wal"}));
    {allocation_probe::scope allocations;DB db;seed(db);queries(db);failures(db);mutations(path.data());}
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(dir)==0);
    std::print("composable expressions: passed; zero measured allocations\n");
}
