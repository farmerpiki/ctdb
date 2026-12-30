#ifndef CTDB_USE_MODULES
#include <array>
#include <memory>
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"strategy line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
namespace ex=ctdb::execution;
using Definition=ctdb::sql::create_table<"CREATE TABLE items(id INTEGER PRIMARY KEY, score INTEGER NOT NULL, name TEXT NOT NULL UNIQUE)",32>;
using Schema=ctdb::sql::catalog<Definition>;
using Row=Definition::row_type;
using Table=ctdb::table<Row,8>;
using Point=ctdb::sql::query<"SELECT score FROM items WHERE id=$1 AND score>$2",Schema>;
using Unique=ctdb::sql::query<"SELECT id FROM items WHERE name=$1",Schema>;
using Page=ctdb::sql::query<"SELECT id FROM items WHERE score>0 OFFSET $1 LIMIT $2",Schema>;

struct Observed:Table {
    mutable int scans{},keys{},uniques{};
    template<class F> bool for_each_while(F&& f) const {++scans;return Table::for_each_while(std::forward<F>(f));}
    template<class F> bool with_key(int key,F&& f) const {++keys;return Table::with_key(key,std::forward<F>(f));}
    template<std::meta::info... Fields,class F> bool with_unique(Row const& probe,F&& f) const {
        ++uniques;return Table::with_unique<Fields...>(probe,std::forward<F>(f));
    }
};
// Do not infer index capabilities from reflected constraints on a row type.
struct Repeated {
    using row_type=Row;
    Row row;
    template<class F> constexpr bool for_each_while(F&& f) const {return f(row) && f(row);}
    template<class F> constexpr void read_scope(F&& f) const {f();}
};
struct Constant {
    using row_type=int;
    static constexpr std::size_t capacity=6;
    std::array<int,6> values{1,2,3,4,5,6};
    template<class F> constexpr bool for_each_while(F&& f) const {for(auto row:values)if(!f(row))return false;return true;}
    template<class F> constexpr void read_scope(F&& f) const {f();}
};
constexpr bool constant_pipeline() {
    Constant input;
    constexpr auto recipe=ex::filter([](int value){return value%2==0;})
        | ex::drop(1) | ex::take(1) | ex::transform([](int value){return value*10;});
    auto rows=ex::scan(input) | ex::prefer(ex::by_key(4),ex::full_scan) | recipe;
    static_assert(decltype(rows)::access==ex::access_kind::scan);
    static_assert(decltype(rows)::max_rows==6);
    int total{};
    if(!rows.for_each_while([&](int row){total+=row;return true;}) || total!=40)return false;
    total=0;rows.for_each([&](int row){total+=row;});
    if(total!=40)return false; // Counters reset for every traversal.
    auto choice=ex::choose(false,ex::scan(input)|ex::take(0),ex::scan(input)|ex::take(2));
    total=0;choice.for_each([&](int row){total+=row;});
    return total==3;
}
static_assert(constant_pipeline());
struct ConstantIndexed {
    using key_type=int;
    using row_type=Row;
    static constexpr std::size_t capacity=2;
    std::array<Row,2> values{{{1,10,"first"},{2,20,"second"}}};
    template<class F> constexpr bool for_each_while(F&& f) const {for(auto const& row:values)if(!f(row))return false;return true;}
    template<class F> constexpr bool with_key(int key,F&& f) const {
        for(auto const& row:values)if(row.id==key) {f(row);return true;}
        return false;
    }
    template<class F> constexpr void read_scope(F&& f) const {f();}
};
constexpr bool constant_sql_generation() {
    ConstantIndexed table;
    auto rows=Point::access_strategy(table,{.p1=2,.p2=1000})
        | ex::transform([](Row const& row){return row.score;});
    static_assert(decltype(rows)::access==ex::access_kind::primary_key && decltype(rows)::max_rows==1);
    int result{};rows.for_each([&](int row){result+=row;});
    return result==20;
}
static_assert(constant_sql_generation());
template<class T> concept scans_temporary=requires {ex::scan(T{});};
static_assert(!scans_temporary<Table> && !scans_temporary<Constant>);
static_assert(!std::invocable<decltype(ex::by_key(1)),ex::scan_strategy<Repeated>>);
static_assert(std::invocable<decltype(ex::prefer(ex::by_key(1),ex::full_scan)),ex::scan_strategy<Repeated>>);
static_assert(ex::row_source<Table> && ex::row_source<Constant> && !ex::row_source<int>);
static_assert(!std::invocable<decltype(ex::filter([](int){})),ex::scan_strategy<Constant>>);
static_assert(!std::invocable<decltype(ex::transform([](int){})),ex::scan_strategy<Constant>>);

// Borrowing protection applies to all public constructors, including const
// rvalues, not just the scan factory.
using ConstantScan=ex::scan_strategy<ConstantIndexed>;
using ConstantKey=ex::key_strategy<ConstantIndexed,int>;
static_assert(std::constructible_from<ConstantScan,ConstantIndexed&>);
static_assert(!std::constructible_from<ConstantScan,ConstantIndexed&&>);
static_assert(!std::constructible_from<ConstantScan,ConstantIndexed const&&>);
static_assert(!std::constructible_from<ConstantKey,ConstantIndexed&&,int>);
static_assert(!std::constructible_from<ConstantKey,ConstantIndexed const&&,int>);
static_assert(!std::invocable<decltype(ex::by_key(4294967297ULL)),ConstantScan>);
static_assert(!std::invocable<decltype(ex::by_key(1.5)),ConstantScan>);
static_assert(!std::invocable<decltype(ex::by_key(1)),ConstantKey>);
static_assert(!std::invocable<decltype(ex::full_scan),ConstantKey>);
static_assert(!std::invocable<decltype(ex::by_key(1)),ConstantKey&>);
struct DerivedScan:ConstantScan {using ConstantScan::ConstantScan;};
static_assert(!std::invocable<decltype(ex::full_scan),DerivedScan>);

struct EmptyStrategy:ex::strategy_interface {};
struct InvalidRule:ex::adaptor_interface {
    template<class S> constexpr int operator()(S&&) const {return 42;}
};
static_assert(!ex::strategy<EmptyStrategy>);
static_assert(!ex::strategy_adaptor_for<InvalidRule,ConstantScan>);
static_assert(std::same_as<std::invoke_result_t<decltype(ex::prefer(InvalidRule{},ex::full_scan)),ConstantScan>,ConstantScan>);

struct ConstantUniqueSource:ConstantIndexed {
    template<std::meta::info... Fields,class F>
    constexpr bool with_unique(Row const& probe,F&& f) const
        requires(ctdb::detail::complete_unique_key<Row,Fields...>()) {
        for(auto const& row:values)if(row.name==probe.name) {f(row);return true;}
        return false;
    }
};
using UniqueScan=ex::scan_strategy<ConstantUniqueSource>;
using UniqueAccess=ex::unique_strategy<ConstantUniqueSource,Row,^^Row::name>;
static_assert(!std::constructible_from<UniqueAccess,ConstantUniqueSource&&,Row>);
static_assert(!std::constructible_from<UniqueAccess,ConstantUniqueSource const&&,Row>);
static_assert(!std::invocable<decltype(ex::full_scan),UniqueAccess>);
static_assert(!std::invocable<decltype(ex::by_unique<^^Row::name>(Row{})),UniqueAccess>);
constexpr bool constant_unique_generation() {
    ConstantUniqueSource table;
    auto rows=Unique::access_strategy(table,{.p1="second"});
    static_assert(decltype(rows)::access==ex::access_kind::unique_key);
    int result{};rows.for_each([&](Row const& row){result+=row.id;});
    using Literal=ctdb::sql::query<"SELECT id FROM items WHERE name='first'",Schema>;
    Literal::access_strategy(table,{}).for_each([&](Row const& row){result+=row.id;});
    return result==3;
}
static_assert(constant_unique_generation());

using CompositeDefinition=ctdb::sql::create_table<"CREATE TABLE pairs(id INTEGER PRIMARY KEY,a INTEGER NOT NULL,b INTEGER NOT NULL,UNIQUE(a,b))">;
using CompositeRow=CompositeDefinition::row_type;
using CompositeTable=ctdb::table<CompositeRow,4>;
using CompositeScan=ex::scan_strategy<CompositeTable>;
using PartialRule=decltype(ex::by_unique<^^CompositeRow::a>(CompositeRow{}));
using CompleteRule=decltype(ex::by_unique<^^CompositeRow::a,^^CompositeRow::b>(CompositeRow{}));
static_assert(!std::invocable<PartialRule,CompositeScan>);
static_assert(std::invocable<CompleteRule,CompositeScan>);
static_assert(!std::invocable<decltype(ex::by_unique<>(CompositeRow{})),CompositeScan>);
static_assert(!std::invocable<decltype(ex::by_unique<^^CompositeRow::a,^^CompositeRow::a>(CompositeRow{})),CompositeScan>);
static_assert(!std::invocable<decltype(ex::by_unique<^^Row::name>(CompositeRow{})),CompositeScan>);
static_assert(std::same_as<std::invoke_result_t<decltype(ex::prefer(PartialRule{CompositeRow{}},ex::full_scan)),CompositeScan>,CompositeScan>);

struct MoveOnlyProjection {
    constexpr MoveOnlyProjection()=default;
    MoveOnlyProjection(MoveOnlyProjection const&)=delete;
    constexpr MoveOnlyProjection(MoveOnlyProjection&&)=default;
    constexpr int operator()(int value) const {return value;}
};
template<class T> concept mutable_selection=requires(T& value) {value.select_left=false;};
constexpr bool immutable_choice_composition() {
    Constant input;
    auto choice=ex::choose(true,ex::scan(input)|ex::transform(MoveOnlyProjection{}),ex::scan(input));
    static_assert(!mutable_selection<decltype(choice)>);
    static_assert(!std::is_move_assignable_v<decltype(choice)>);
    static_assert(std::move_constructible<decltype(choice)>);
    auto rows=std::move(choice)|ex::take(2);
    int sum{};rows.for_each([&](int value){sum+=value;});
    return sum==3;
}
static_assert(immutable_choice_composition());

int main() {
    Observed table;
    for(int i=1;i<=6;++i)CHECK(table.insert({i,i*10,i==1?"first":i==2?"second":i==3?"third":i==4?"fourth":i==5?"fifth":"sixth"}));
    // A move-only recipe stays move-only; no std::function or owning erasure.
    auto bound=std::make_unique<int>(30);
    auto recipe=ex::filter([threshold=std::move(bound)](Row const& row){return row.score>=*threshold;})
        | ex::take(2) | ex::transform([](Row const& row)->int const& {return row.score;});
    static_assert(!std::copy_constructible<decltype(recipe)>);
    static_assert(!std::invocable<decltype(recipe)&,ex::scan_strategy<Observed>>);
    static_assert(std::invocable<decltype(recipe)&&,ex::scan_strategy<Observed>>);
    auto move_rows=ex::scan(table) | std::move(recipe);
    allocation_probe::scope allocations;
    std::array<int,8> values{};std::size_t count{};
    CHECK(move_rows.for_each_while([&](int value){values[count++]=value;return true;}));
    CHECK(count==2 && values[0]==30 && values[1]==40);
    count=0;move_rows.for_each([&](int){++count;});CHECK(count==2);
    CHECK(!move_rows.for_each_while([](int){return false;}));
    count=0;
    auto empty=ex::scan(table)|ex::take(0);
    auto const scans=table.scans;
    CHECK(empty.for_each_while([](auto){CHECK(false);return true;}));CHECK(table.scans==scans);
    auto disabled=ex::scan(table)|ex::when(false);
    CHECK(disabled.for_each_while([](auto){CHECK(false);return true;}));CHECK(table.scans==scans);
    auto point=Point::access_strategy(table,{.p1=2,.p2=1000});
    static_assert(decltype(point)::access==ex::access_kind::primary_key && decltype(point)::max_rows==1);
    static_assert(decltype(ex::scan(point))::max_rows==1);
    CHECK(table.keys==0); // Generation is lazy; predicates are a separate stage.
    CHECK(point.for_each_while([&](auto const& row){CHECK(row.id==2);++count;return true;}));CHECK(count==1);
    CHECK(Point{}.execute(ctdb::sql::bind<Schema>(table),{.p1=2,.p2=1000},[](auto){CHECK(false);}));
    CHECK(!point.for_each_while([](auto){return false;}));
    auto missing=Point::access_strategy(table,{.p1=99,.p2={}});
    CHECK(missing.for_each_while([](auto){CHECK(false);return true;}));
    auto const keys=table.keys;
    CHECK(Point::access_strategy(table,{}).for_each_while([](auto){CHECK(false);return true;}));CHECK(table.keys==keys);
    using Wide=ctdb::sql::query<"SELECT id FROM items WHERE id=4294967297",Schema>;
    CHECK(Wide::access_strategy(table,{}).for_each_while([](auto){CHECK(false);return true;}));CHECK(table.keys==keys);
    auto unique=Unique::access_strategy(table,{.p1="third"});
    static_assert(decltype(unique)::access==ex::access_kind::unique_key);
    CHECK(table.uniques==0);
    unique.for_each([](Row const& row){CHECK(row.id==3);});CHECK(table.uniques==1);
    auto fallback=ex::scan(table)|ex::filter([](Row const& row){return row.score>=20;});
    auto access=Point::access_strategy(fallback,{.p1=3,.p2=10});
    static_assert(decltype(access)::access==ex::access_kind::scan);
    count=0;CHECK(Point{}.execute(ctdb::sql::bind<Schema>(fallback),{.p1=3,.p2=10},[&](auto row){CHECK(row.score==30);++count;}));CHECK(count==1);
    Repeated repeated{{3,30,"third"}};
    count=0;CHECK(Unique{}.execute(ctdb::sql::bind<Schema>(repeated),{.p1="third"},[&](auto row){CHECK(row.id==3);++count;}));CHECK(count==2);
    auto choose=ex::choose(false,ex::scan(table)|ex::by_key(1),ex::scan(repeated));
    count=0;choose.for_each([&](Row const& row){CHECK(row.id==3);++count;});CHECK(count==2);
    count=0;CHECK(Page{}.execute(ctdb::sql::bind<Schema>(table),{.p1=2,.p2=2},[&](auto row){CHECK(row.id==3+static_cast<int>(count++));}));CHECK(count==2);
    count=0;CHECK(Page{}.execute(ctdb::sql::bind<Schema>(table),{.p1=10,.p2=2},[&](auto){++count;}));CHECK(count==0);
    // Borrowed text and temporary projected headers stay under the source guard.
    auto names=ex::scan(table)|ex::transform([](Row const& row){return row.name;});
    names.for_each([&](std::string_view value){CHECK(!value.empty());CHECK(table.erase(1).error()==ctdb::error::readers_active);});
    auto references=ex::scan(table)|ex::transform([](Row const& row)->Row const& {return row;});
    references.for_each([&](Row const& row){CHECK(row.id>0);CHECK(table.has_readers());});
    auto nested=ex::scan(table)|ex::filter([&](Row const& row){
        ex::scan(table).for_each([&](Row const& other){CHECK(table.has_readers() && other.id>0);});return row.id==1;
    });
    nested.for_each([&](Row const& row){CHECK(row.id==1 && table.has_readers());});
    struct failure {};
    try {names.for_each([](auto){throw failure{};});CHECK(false);}catch(failure const&) {}
    CHECK(!table.has_readers());CHECK(table.replace(1,{1,11,"first"}));
    // Generation freezes a strategy, never a row address or old index entry.
    CHECK(table.replace(2,{2,22,"second"}));
    point.for_each([](Row const& row){CHECK(row.id==2 && row.score==22);});
    CHECK(table.erase(2));point.for_each([](auto){CHECK(false);});
    CHECK(table.insert({2,222,"second"}));
    point.for_each([](Row const& row){CHECK(row.id==2 && row.score==222);});
    CHECK(table.erase(3));unique.for_each([](auto){CHECK(false);});
    CHECK(table.insert({7,70,"third"}));unique.for_each([](Row const& row){CHECK(row.id==7);});
    // The immutable branch used by traversal is the one pinned for preflight.
    Table other;
    CHECK(other.insert({8,80,"other"}));
    auto pinned=ex::choose(true,ex::scan(table),ex::scan(other));
    pinned.read_scope([&] {
        CHECK(table.has_readers() && !other.has_readers());
        pinned.for_each([&](Row const&) {
            CHECK(table.has_readers() && !other.has_readers());
            CHECK(table.erase(1).error()==ctdb::error::readers_active);
        });
    });
    CHECK(!table.has_readers() && !other.has_readers());
    CompositeTable pairs;
    CHECK(pairs.insert({1,2,3}));
    auto complete=ex::scan(pairs)|ex::prefer(ex::by_unique<^^CompositeRow::a>(CompositeRow{1,2,3}),
        ex::by_unique<^^CompositeRow::a,^^CompositeRow::b>(CompositeRow{1,2,3}),ex::full_scan);
    static_assert(decltype(complete)::access==ex::access_kind::unique_key);
    count=0;complete.for_each([&](CompositeRow const& row){CHECK(row.id==1);++count;});CHECK(count==1);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
