#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"result names line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<R"(CREATE TABLE t(id INTEGER PRIMARY KEY,class INTEGER,"a-b" TEXT))",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Row>consteval auto labels() {
    std::vector<std::string_view> result;
    for(auto member:ctdb::detail::members<Row>())result.push_back(ctdb::sql::column_name_of(member));
    return result;
}
using Reserved=Q<"SELECT TRUE AS true,FALSE AS false,1 AS from">;
static_assert(labels<Reserved::result_type>()==std::vector<std::string_view>{"true","false","from"});
using Literals=Q<"SELECT 1,2+3,TRUE,NULL">;
static_assert(labels<Literals::result_type>()==std::vector<std::string_view>{"?column?","?column?","?column?","?column?"});
using Casts=Q<"SELECT 1::INTEGER,1::SMALLINT,1::BIGINT,TRUE::BOOLEAN,'x'::TEXT,class::BIGINT FROM t">;
static_assert(labels<Casts::result_type>()==std::vector<std::string_view>{"int4","int2","int8","bool","text","class"});
using Functions=Q<"SELECT abs(-1),COALESCE(1),NULLIF(1,2),GREATEST(1,2),LEAST(1,2),TRIM(' x '),TRIM(LEADING FROM ' x '),POSITION('x' IN 'xx'),length('x'),character_length('x'),char_length('x'),gcd(4,2),num_nulls(NULL)">;
static_assert(labels<Functions::result_type>()==std::vector<std::string_view>{"abs","coalesce","nullif","greatest","least","btrim","ltrim","position","length","character_length","char_length","gcd","num_nulls"});
using Cases=Q<"SELECT CASE WHEN TRUE THEN 1 ELSE 2 END,CASE WHEN TRUE THEN 1 ELSE class END,CASE WHEN TRUE THEN 1 ELSE coalesce(2) END,(CASE WHEN TRUE THEN 1 ELSE 2 END)::BIGINT FROM t">;
static_assert(labels<Cases::result_type>()==std::vector<std::string_view>{"case","class","coalesce","int8"});
using SingleArgument=Q<"SELECT COALESCE(class),GREATEST(class),LEAST(class) FROM t">;
static_assert(labels<SingleArgument::result_type>()==std::vector<std::string_view>{"coalesce","greatest","least"});
using Collision=Q<R"(SELECT 1 AS class,2 AS r_class,3 AS "a-b",4 AS "a b",5 AS "__x",6 AS result_type)">;
static_assert(std::same_as<decltype(Collision::result_type::r_class_2),std::int32_t>);
static_assert(std::same_as<decltype(Collision::result_type::r_class),std::int32_t>);
static_assert(std::same_as<decltype(Collision::result_type::r_a_b),std::int32_t>);
static_assert(std::same_as<decltype(Collision::result_type::r_a_b_2),std::int32_t>);
static_assert(std::same_as<decltype(Collision::result_type::r_x),std::int32_t>);
static_assert(std::same_as<decltype(Collision::result_type::r_result_type),std::int32_t>);
static_assert(std::same_as<decltype(ctdb::sql::get<0>(std::declval<Collision::result_type const&>())),std::int32_t const&>);
static_assert(std::same_as<decltype(ctdb::sql::get<"class">(std::declval<Collision::result_type&&>())),std::int32_t&&>);
using Parent=ctdb::sql::create_table<"CREATE TABLE parent(class SERIAL PRIMARY KEY)">;
using Child=ctdb::sql::create_table<"CREATE TABLE child(id INTEGER PRIMARY KEY,class INTEGER REFERENCES parent(class))">;
using NamedSchema=ctdb::sql::catalog<Parent,Child>;
static_assert(ctdb::detail::foreign_keys<NamedSchema>().size()==1);
static_assert(ctdb::detail::sequence_bank<NamedSchema>::index<"parent","class">()==0);
int main() {
    char directory[]="/dev/shm/ctdb-names-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    ctdb::transactional_database<C,16384,16> db;CHECK(db.create(path.data()));
    {
        allocation_probe::scope allocations;
        CHECK(db.begin());CHECK(db.insert<"t">({1,10,"one"}));CHECK(db.insert<"t">({2,20,"two"}));CHECK(db.commit());
        CHECK(Literals{}.execute(db.view(),[](auto row){CHECK(row.r_column==1 && row.r_column_2==5);CHECK(ctdb::sql::get<2>(row)==true);}));
        CHECK(Collision{}.execute(db.view(),[](auto row){CHECK(row.r_class_2==1 && row.r_class==2);CHECK(ctdb::sql::get<"a-b">(row)==3);}));
        using Order=Q<"SELECT class,class FROM t ORDER BY class DESC">;
        std::array<Order::workspace_type,16> scratch;std::size_t seen{};
        CHECK(Order{}.execute(db.view(),[&](auto row){CHECK(ctdb::sql::get<0>(row)==(seen++?10:20));CHECK(ctdb::sql::get<0>(row)==ctdb::sql::get<1>(row));},scratch));CHECK(seen==2);
        using Repeated=Q<"SELECT sum(class),sum(class) FROM t ORDER BY sum">;
        std::array<Repeated::workspace_type,16> repeated;
        CHECK(Repeated{}.execute(db.view(),[](auto row){CHECK(row.sum==30 && row.r_sum==30);},repeated));
        using Group=Q<"SELECT class+1 AS x,class+1 AS x FROM t GROUP BY x ORDER BY x">;
        std::array<Group::workspace_type,16> grouped;seen=0;
        CHECK(Group{}.execute(db.view(),[&](auto row){CHECK(row.x==(seen++?21:11) && row.r_x==row.x);},grouped));CHECK(seen==2);
        using Chain=S<R"(WITH c AS(SELECT class,"a-b" FROM t), d("class","a-b") AS(TABLE c) SELECT * FROM d ORDER BY class)">;
        Chain::workspace<16> chain;seen=0;
        CHECK(Chain{}.execute(db,{},chain,[&](auto row){CHECK(row.r_class==(seen++?20:10));CHECK(!ctdb::sql::get<"a-b">(row)->empty());}));CHECK(seen==2);
        using Unnamed=S<R"(WITH c AS(SELECT 1+2) SELECT "?column?" FROM c)">;
        Unnamed::workspace<2> unnamed;
        CHECK(Unnamed{}.execute(db,{},unnamed,[](auto row){CHECK(ctdb::sql::get<"?column?">(row)==3);}));
        using Duplicates=S<"WITH c AS(SELECT 1,2), d(a,b) AS(TABLE c) SELECT a+b FROM d">;
        Duplicates::workspace<2> duplicates;
        CHECK(Duplicates{}.execute(db,{},duplicates,[](auto row){CHECK(ctdb::sql::get<0>(row)==3);}));
        using Mutation=S<R"(UPDATE t SET class=class+1,"a-b"='updated' WHERE id=1 RETURNING class,"a-b",class+1)">;
        Mutation::workspace<16> mutation;
        CHECK(Mutation{}.execute(db,{},mutation,[](auto row){CHECK(row.r_class==11 && row.r_a_b=="updated" && row.r_column==12);}));
        using Failed=S<"WITH gone AS(DELETE FROM t RETURNING class) SELECT 1/0 FROM gone">;
        Failed::workspace<16> failed;
        CHECK(!Failed{}.execute(db,{},failed,[](auto){CHECK(false);}));CHECK(db.get_table<"t">().size()==2);
        CHECK(db.compact());CHECK(db.close());CHECK(db.open(path.data()));
        CHECK(Q<R"(SELECT class,"a-b" FROM t WHERE id=1)">{}.execute(db.view(),[](auto row){CHECK(row.r_class==11 && row.r_a_b=="updated");}));
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(db.close());CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
