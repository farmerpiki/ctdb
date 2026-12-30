#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::print(stderr, "expression line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)
using Items=ctdb::sql::create_table<"CREATE TABLE items(id INTEGER PRIMARY KEY,n INTEGER,flag BOOLEAN,label TEXT,small SMALLINT,big BIGINT)",16>;
using Copies=ctdb::sql::create_table<"CREATE TABLE copies(id INTEGER PRIMARY KEY,n INTEGER NOT NULL,label TEXT NOT NULL)",32>;
using Schema=ctdb::sql::catalog<Items,Copies>;
using DB=ctdb::database<Schema,16,16>;
using WAL=ctdb::transactional_database<Schema,8192,16,16>;
template<ctdb::sql::fixed_string SQL> using Q=ctdb::sql::query<SQL,Schema>;
template<ctdb::sql::fixed_string SQL> using S=ctdb::sql::statement<SQL,Schema>;
using Conditional=Q<"SELECT id,COALESCE(n,7) AS value,CASE WHEN flag THEN 'yes' WHEN n=0 THEN 'zero' ELSE COALESCE(label,'missing') END AS tag,NULLIF(n,0) AS nonzero FROM items ORDER BY id">;
static_assert(std::same_as<decltype(Conditional::result_type::value),std::int32_t>);
static_assert(std::same_as<decltype(Conditional::result_type::tag),std::string_view>);
static_assert(std::same_as<decltype(Conditional::result_type::nonzero),std::optional<std::int32_t>>);
using Promoted=Q<"SELECT COALESCE(small,n,big,0) AS v FROM items">;
static_assert(std::same_as<decltype(Promoted::result_type::v),std::int64_t>);
using TextBounds=Q<"SELECT NULLIF(label,'long literal exceeding the field budget') AS a,COALESCE('x',label) AS b FROM items">;
static_assert(ctdb::detail::text_capacity(^^TextBounds::result_type::a)==16);
static_assert(ctdb::detail::text_capacity(^^TextBounds::result_type::b)==1);
using MissingElse=Q<"SELECT CASE WHEN flag THEN n END AS v FROM items">;
static_assert(std::same_as<decltype(MissingElse::result_type::v),std::optional<std::int32_t>>);
using NarrowNullif=Q<"SELECT NULLIF(small,32768) AS v FROM items">;
static_assert(std::same_as<decltype(NarrowNullif::result_type::v),std::optional<std::int16_t>>);
using NestedNullif=Q<"SELECT NULLIF(COALESCE(small,$1),big) AS v FROM items">;
static_assert(std::same_as<decltype(NestedNullif::parameters::p1),std::optional<std::int16_t>>);
static_assert(std::same_as<decltype(NestedNullif::result_type::v),std::optional<std::int16_t>>);
using Nulls=Q<"SELECT NULL AS a,COALESCE(NULL,NULL) AS b FROM items">;
static_assert(std::same_as<decltype(Nulls::result_type::a),std::optional<std::string_view>>);
using Literal=Q<"SELECT 2147483648 AS wide,-7 AS n,true AS flag,'' AS label FROM items">;
static_assert(std::same_as<decltype(Literal::result_type::wide),std::int64_t>);
constexpr std::array<Items::row_type,4> rows{{{1,{}, {},{}, {},{}},{2,0,false,"",2,20},{3,10,true,"Alpha",{},30},{4,20,{},"beta",{}, {}}}};
template<class Engine>void fill(Engine& db){for(auto const& row:rows)CHECK(db.template insert<"items">(row));}
template<class Engine>void queries(Engine const& db) {
    std::array<Conditional::workspace_type,8> scratch;unsigned count{};
    constexpr std::array expected{7,0,10,20};constexpr std::array<std::string_view,4> tags{"missing","zero","yes","beta"};
    CHECK(Conditional{}.execute(db.view(),[&](auto r){CHECK(r.id==int(count+1));CHECK(r.value==expected[count] && r.tag==tags[count]);CHECK(r.nonzero==(count<2?std::optional<int>{}:std::optional<int>{expected[count]}));++count;},scratch));CHECK(count==4);
    count=0;CHECK(Promoted{}.execute(db.view(),[&](auto r){constexpr std::array<std::int64_t,4> values{0,2,10,20};CHECK(r.v==values[count++]);}));CHECK(count==4);
    count=0;CHECK(MissingElse{}.execute(db.view(),[&](auto r){CHECK(r.v==(count==2?std::optional<int>{10}:std::optional<int>{}));++count;}));CHECK(count==4);
    count=0;CHECK(NarrowNullif{}.execute(db.view(),[&](auto r){CHECK(r.v==(count==1?std::optional<std::int16_t>{2}:std::optional<std::int16_t>{}));++count;}));
    count=0;CHECK(NestedNullif{}.execute(db.view(),{INT16_MAX},[&](auto r){CHECK(r.v==(count==1?2:INT16_MAX));++count;}));CHECK(count==4);
    CHECK(Nulls{}.execute(db.view(),[](auto r){CHECK(!r.a && !r.b);}));
    CHECK(Literal{}.execute(db.view(),[](auto r){CHECK(r.wide==2147483648LL && r.n==-7 && r.flag && r.label.empty());}));
    using Params=Q<"SELECT id,COALESCE(n,$1,9) AS n,COALESCE(label,$2,'none') AS label FROM items WHERE id=$3">;
    static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<int>>);
    count=0;CHECK(Params{}.execute(db.view(),{42,"borrowed",1},[&](auto r){CHECK(r.n==42 && r.label=="borrowed");++count;}));CHECK(count==1);
    CHECK(Params{}.execute(db.view(),{std::nullopt,std::nullopt,1},[](auto r){CHECK(r.n==9 && r.label=="none");}));
    using Nested=Q<"SELECT CASE WHEN flag IS UNKNOWN THEN COALESCE(NULLIF(n,20),99) ELSE CASE WHEN n=0 THEN 5 ELSE n END END AS value FROM items ORDER BY value">;
    std::array<Nested::workspace_type,8> nested;count=0;
    CHECK(Nested{}.execute(db.view(),[&](auto r){constexpr std::array<int,4> values{5,10,99,99};CHECK(r.value==values[count++]);},nested));CHECK(count==4);
    using Group=Q<"SELECT COALESCE(flag,false) AS active,COUNT(*) AS n FROM items GROUP BY active ORDER BY active">;
    std::array<Group::workspace_type,8> group;count=0;
    CHECK(Group{}.execute(db.view(),[&](auto r){CHECK(r.active==(count==1));CHECK(r.n==(count==0?3:1));++count;},group));CHECK(count==2);
    using Distinct=Q<"SELECT DISTINCT COALESCE(flag,false) AS active FROM items ORDER BY active DESC LIMIT 1">;
    std::array<Distinct::workspace_type,8> distinct;count=0;CHECK(Distinct{}.execute(db.view(),[&](auto r){CHECK(r.active);++count;},distinct));CHECK(count==1);
    using Join=Q<"SELECT a.id,COALESCE(a.n,b.n,42) AS value FROM items a JOIN items b ON a.id=b.id WHERE a.id=1">;
    CHECK(Join{}.execute(db.view(),[](auto r){CHECK(r.id==1 && r.value==42);}));
    using Empty=Q<"SELECT COALESCE(n,7) AS value FROM items WHERE NULL">;
    CHECK(Empty{}.execute(db.view(),[](auto){CHECK(false);}));
}
void laziness(DB& db) {
    using Lazy=Q<"SELECT id,CASE WHEN id=1 THEN 'first' WHEN label LIKE $1 THEN 'matched' ELSE 'other' END AS label FROM items WHERE id=1">;
    CHECK(Lazy{}.execute(db.view(),{"bad\\"},[](auto r){CHECK(r.id==1 && r.label=="first");}));
    using Coalesce=Q<"SELECT COALESCE(label,CASE WHEN label LIKE $1 THEN 'matched' ELSE 'other' END) AS label FROM items WHERE id=3">;
    CHECK(Coalesce{}.execute(db.view(),{"bad\\"},[](auto r){CHECK(r.label=="Alpha");}));
    using Invalid=Q<"SELECT CASE WHEN id=1 THEN 'first' WHEN label LIKE $1 THEN 'yes' ELSE 'no' END AS result FROM items">;
    auto bad=Invalid{}.execute(db.view(),{"bad\\"},[](auto){CHECK(false);});CHECK(!bad && bad.error()==ctdb::error::invalid_pattern);
    std::array<char,257> long_text;long_text.fill('x');
    using Text=Q<"SELECT COALESCE(label,$1) AS result FROM items WHERE id=$2">;
    CHECK(Text{}.execute(db.view(),{std::string_view(long_text.data(),long_text.size()),3},[](auto r){CHECK(r.result=="Alpha");}));
    bad=Text{}.execute(db.view(),{std::string_view(long_text.data(),long_text.size()),1},[](auto){CHECK(false);});CHECK(!bad && bad.error()==ctdb::error::text_too_long);
    using Zero=Q<"SELECT CASE WHEN label LIKE $1 THEN 'yes' ELSE 'no' END AS result FROM items LIMIT 0">;
    CHECK(Zero{}.execute(db.view(),{"bad\\"},[](auto){CHECK(false);}));
}
template<class Statement,class Action>void run(WAL& db,Action action,typename Statement::parameters params={}) {
    typename Statement::template workspace<16> work;auto result=Statement{}.execute(db,params,work,action);
    if(!result)std::print(stderr, "SQL: {}\n", Statement::sql_text);
    CHECK(result);
}
void transactions(char const* path) {
    WAL db;CHECK(db.create(path));CHECK(db.begin());fill(db);CHECK(db.commit());queries(db);
    using Insert=S<"INSERT INTO items(id,n,flag,label) VALUES(5,COALESCE(NULL,11),CASE WHEN true THEN false END,COALESCE(NULL,'new')) RETURNING id,COALESCE(n,0) AS value">;
    run<Insert>(db,[](auto r){CHECK(r.id==5 && r.value==11);});
    using Update=S<"UPDATE items SET n=COALESCE(n,13),label=CASE WHEN flag THEN 'active' ELSE COALESCE(label,'empty') END WHERE id=1 RETURNING id,COALESCE(label,$1) AS label">;
    run<Update>(db,[](auto r){CHECK(r.id==1 && r.label=="empty");},{"fallback"});
    using Upsert=S<"INSERT INTO items(id,n,label) VALUES(1,17,'candidate') ON CONFLICT(id) DO UPDATE SET n=COALESCE(excluded.n,items.n),label=CASE WHEN items.flag IS NULL THEN excluded.label ELSE items.label END RETURNING n,label">;
    run<Upsert>(db,[](auto r){CHECK(r.n==17 && r.label=="candidate");});
    using Bound=S<"UPDATE items SET n=COALESCE(n,$2) WHERE id=$1 RETURNING n">;
    run<Bound>(db,[](auto r){CHECK(r.n==20);},{4,std::nullopt});
    using Copy=S<"WITH selected AS(SELECT id,COALESCE(n,0) AS n,CASE WHEN flag THEN 'active' ELSE COALESCE(label,'empty') END AS label FROM items) INSERT INTO copies SELECT * FROM selected RETURNING *">;
    unsigned count{};run<Copy>(db,[&](auto r){CHECK(r.n>=0);++count;});CHECK(count==5);
    using Atomic=S<"UPDATE items SET n=COALESCE(NULL,123) RETURNING id,CASE WHEN id=1 THEN 'first' WHEN label LIKE $1 THEN 'yes' ELSE 'no' END AS result">;
    Atomic::workspace<16> work;auto failed=Atomic{}.execute(db,{"bad\\"},work,[](auto){CHECK(false);});CHECK(!failed && failed.error().record==ctdb::error::invalid_pattern);
    CHECK(db.get_table<"items">().with_key(1,[](auto r){CHECK(r.n==17);}));
    using BadSet=S<"UPDATE items SET n=CASE WHEN label LIKE $1 THEN 99 ELSE 88 END RETURNING *">;
    BadSet::workspace<16> bad_work;failed=BadSet{}.execute(db,{"bad\\"},bad_work,[](auto){CHECK(false);});CHECK(!failed && failed.error().record==ctdb::error::invalid_pattern);
    using Delete=S<"WITH removed AS(DELETE FROM items WHERE id=5 RETURNING id,COALESCE(label,'missing') AS label) SELECT CASE WHEN id=5 THEN label ELSE 'bad' END AS label FROM removed">;
    run<Delete>(db,[](auto r){CHECK(r.label=="new");});
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));CHECK(db.get_table<"copies">().size()==5);CHECK(!db.get_table<"items">().contains(5));
    CHECK(db.get_table<"items">().with_key(1,[](auto r){CHECK(r.n==17 && r.label=="candidate");}));CHECK(db.close());
}
int main() {
    char dir[]="/dev/shm/ctdb-expressions-XXXXXX";CHECK(::mkdtemp(dir));std::array<char,256> path{};CHECK(ctdb::detail::disk::c_string(path, {dir, "/wal"}));
    {allocation_probe::scope probe;DB db;fill(db);queries(db);laziness(db);transactions(path.data());}
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(dir)==0);std::print("conditional expressions: passed; zero measured allocations\n");
}
