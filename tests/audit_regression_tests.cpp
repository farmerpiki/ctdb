#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <cstdlib>
#include <limits>
#include <print>
#include <random>
#endif
#include <ctdb/api.hpp>

#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"audit regression line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using Guarded=ctdb::sql::create_table<R"(CREATE TABLE guarded(id INTEGER PRIMARY KEY,
    t TIME(0) NOT NULL CHECK(t<TIME '00:00:01'),
    stamp TIMESTAMP(0) NOT NULL CHECK(stamp<TIMESTAMP '2000-01-01 00:00:01')))">;
using Relaxed=ctdb::sql::create_table<R"(CREATE TABLE relaxed(id INTEGER PRIMARY KEY,
    t TIME(0) NOT NULL CHECK(t<=TIME '00:00:01'),
    stamp TIMESTAMP(0) NOT NULL CHECK(stamp<=TIMESTAMP '2000-01-01 00:00:01')))">;
using Parent=ctdb::sql::create_table<R"(CREATE TABLE parent(id INTEGER PRIMARY KEY,
    t TIME(0) UNIQUE,stamp TIMESTAMP(0) UNIQUE))">;
using Child=ctdb::sql::create_table<R"(CREATE TABLE child(id INTEGER PRIMARY KEY,
    t TIME(0) REFERENCES parent(t),stamp TIMESTAMP(0) REFERENCES parent(stamp)))">;
using Schema=ctdb::sql::catalog<Guarded,Relaxed,Parent,Child>;
using TemporalCodec=ctdb::detail::row_codec<Parent::row_type>;
static_assert(TemporalCodec::normalizes_assignment && !TemporalCodec::normalizes_text);

void expect_error(auto const& result,ctdb::error error) {
    CHECK(!result);CHECK(result.error()==error);
}
void temporal_assignments(auto& db) {
    expect_error(db.template insert<"guarded">({1,{900'000},{100'000}}),ctdb::error::check_violation);
    expect_error(db.template insert<"guarded">({1,{100'000},{900'000}}),ctdb::error::check_violation);
    CHECK(db.template insert<"guarded">({1,{100'000},{100'000}}));
    expect_error(db.template replace<"guarded">(1,{1,{900'000},{100'000}}),ctdb::error::check_violation);
    CHECK(db.template insert<"relaxed">({1,{1'100'000},{1'100'000}}));
    CHECK(db.template get_table<"relaxed">().with_key(1,[](auto row) {
        CHECK(row.t.microseconds==1'000'000 && row.stamp.microseconds==1'000'000);
    }));
    CHECK(db.template insert<"parent">({1,ctdb::time_value{1'000'000},ctdb::timestamp_value{1'000'000}}));
    CHECK(db.template insert<"child">({1,ctdb::time_value{900'000},ctdb::timestamp_value{900'000}}));
    CHECK(db.template replace<"child">(1,{1,ctdb::time_value{1'100'000},ctdb::timestamp_value{1'100'000}}));
    CHECK(db.template get_table<"child">().with_key(1,[](auto row) {
        CHECK(row.t->microseconds==1'000'000 && row.stamp->microseconds==1'000'000);
    }));
    CHECK(db.template replace<"parent">(1,{1,ctdb::time_value{900'000},ctdb::timestamp_value{900'000}}));
    expect_error(db.template erase<"parent">(1),ctdb::error::referenced_row);
    auto const& parent=db.template get_table<"parent">();
    Parent::row_type probe{2,ctdb::time_value{900'000},ctdb::timestamp_value{900'000}};
    auto const conflict=parent.conflicting_key(probe);
    CHECK(conflict && *conflict==1);
    auto const time=parent.template conflicting_key<^^Parent::row_type::t>(probe);
    auto const stamp=parent.template conflicting_key<^^Parent::row_type::stamp>(probe);
    CHECK(time && *time==1 && stamp && *stamp==1);
    CHECK(!parent.template with_unique<^^Parent::row_type::t>(probe,[](auto){CHECK(false);}));
    CHECK(!parent.template with_unique<^^Parent::row_type::stamp>(probe,[](auto){CHECK(false);}));
    expect_error(db.template insert<"parent">(probe),ctdb::error::duplicate_key);
    CHECK(db.template erase<"child">(1));
    CHECK(db.template replace<"parent">(1,{1,{},{}}));
    CHECK(parent.with_key(1,[](auto row){CHECK(!row.t && !row.stamp);}));
}

struct Indexed {
    [[=ctdb::primary_key{}]] std::int64_t id;
    [[=ctdb::unique_key{0}]] std::int64_t code;
};
static_assert([] consteval {
    using Codec=ctdb::detail::row_codec<Indexed>;
    using Projection=ctdb::detail::unique_projection<Indexed,0>;
    auto const row=Codec::encode({1,9});
    auto const same=Codec::encode({2,9});
    auto const different=Codec::encode({1,10});
    return Projection::indexed<true>(row) && Projection::equal<true,true>(row,same) &&
        !Projection::equal<true,true>(row,different) && Projection::equal<true,false>(row,Indexed{2,9});
}());
void index_churn() {
    constexpr std::size_t capacity=16,buckets=2*capacity+1;
    constexpr auto code_base=static_cast<std::int64_t>(buckets-2)-static_cast<std::int64_t>(0x9e3779b9ULL%buckets);
    ctdb::table<Indexed,capacity> table;
    // Make both indexes wrap their collision clusters around the array boundary.
    for(std::size_t i=0;i<capacity;++i) {
        auto const id=static_cast<std::int64_t>(buckets-2+i*buckets);
        auto const code=code_base+static_cast<std::int64_t>(i*buckets);
        CHECK(table.insert({id,code}));
    }
    std::array<bool,capacity> live;live.fill(true);
    for(auto i:std::array<std::size_t,6>{0,8,15,1,7,14}) {
        CHECK(table.erase(static_cast<std::int64_t>(buckets-2+i*buckets)));live[i]=false;
        for(std::size_t j=0;j<capacity;++j) {
            auto const id=static_cast<std::int64_t>(buckets-2+j*buckets);
            auto const code=code_base+static_cast<std::int64_t>(j*buckets);
            CHECK(table.contains(id)==live[j]);
            CHECK(table.with_unique<^^Indexed::code>({0,code},[&](auto row){CHECK(row.id==id);})==live[j]);
        }
    }
    for(std::size_t i=0;i<capacity;++i)if(live[i])CHECK(table.erase(static_cast<std::int64_t>(buckets-2+i*buckets)));
    std::array<std::optional<std::int64_t>,capacity> model{};
    std::mt19937 random(8127);
    for(std::size_t iteration=0;iteration<10'000;++iteration) {
        auto const key=static_cast<std::int64_t>(random()%capacity);
        auto const code=static_cast<std::int64_t>(random()%capacity);
        if(random()%3==0) {
            auto const result=table.erase(key);
            CHECK(bool(result)==model[key].has_value());model[key].reset();
        } else {
            auto const duplicate=std::ranges::any_of(std::views::iota(std::size_t{},capacity),[&](auto i){return i!=static_cast<std::size_t>(key) && model[i]==code;});
            auto const result=model[key]?table.replace(key,{key,code}):table.insert({key,code});
            CHECK(bool(result)==!duplicate);if(result)model[key]=code;
        }
        for(std::size_t i=0;i<capacity;++i) {
            CHECK(table.contains(static_cast<std::int64_t>(i))==model[i].has_value());
            auto const expected=std::ranges::find(model,std::optional{static_cast<std::int64_t>(i)});
            CHECK(table.with_unique<^^Indexed::code>({0,static_cast<std::int64_t>(i)},[&](auto row){
                CHECK(expected!=model.end() && row.id==expected-model.begin());
            })==(expected!=model.end()));
        }
    }
}

using F=ctdb::detail::string_function;
static_assert(*ctdb::detail::string_value<F::left>("é😊x","",2)=="é😊");
static_assert(*ctdb::detail::string_value<F::left>("é😊x","",-1)=="é😊");
static_assert(*ctdb::detail::string_value<F::right>("é😊x","",-1)=="😊x");
static_assert(*ctdb::detail::string_value<F::substring>("é😊xyz","",2,2)=="😊x");
static_assert(*ctdb::detail::string_value<F::substring>("é😊xyz","",-1,3)=="é");
static_assert(*ctdb::detail::string_value<F::ltrim>("éé😊x","é")=="😊x");
void utf8_edges() {
    std::string_view const invalid="ok\xff";
    expect_error(ctdb::detail::string_value<F::left>(invalid,"",1),ctdb::error::invalid_text_encoding);
    expect_error(ctdb::detail::string_value<F::ltrim>(invalid),ctdb::error::invalid_text_encoding);
    expect_error(ctdb::detail::string_value<F::substring>(invalid,"",1,1),ctdb::error::invalid_text_encoding);
    CHECK(ctdb::detail::string_value<F::left>("é😊","",std::numeric_limits<std::int32_t>::min())->empty());
    CHECK(ctdb::detail::string_value<F::right>("é😊","",std::numeric_limits<std::int32_t>::min())->empty());
    CHECK(ctdb::detail::string_value<F::substring>("é😊","",std::numeric_limits<std::int32_t>::max(),1)->empty());
    CHECK(ctdb::detail::string_value<F::ltrim>("éé","é")->empty());
    expect_error(ctdb::detail::string_value<F::substring>("é😊","",1,-1),ctdb::error::substring_error);
}
void invalid_sql_temporal(auto& db) {
    using Insert=ctdb::sql::statement<"INSERT INTO parent VALUES(2,$1,$2) RETURNING id",Schema>;
    Insert::workspace<4> work;
    auto const before=db.template get_table<"parent">().size();
    auto const invalid=std::numeric_limits<std::int64_t>::max();
    auto const result=Insert{}.execute(db,{ctdb::time_value{invalid},ctdb::timestamp_value{0}},work,[](auto){CHECK(false);});
    CHECK(!result && result.error().record==ctdb::error::datetime_overflow);
    CHECK(db.template get_table<"parent">().size()==before);
}
void unconstrained_replacement() {
    using Plain=ctdb::sql::create_table<"CREATE TABLE plain(id INTEGER PRIMARY KEY,v TEXT NOT NULL)",8>;
    using Other=ctdb::sql::create_table<"CREATE TABLE other(id INTEGER PRIMARY KEY)">;
    ctdb::database<ctdb::sql::catalog<Plain,Other>,2,2> db;
    CHECK(db.insert<"plain">({1,"alpha"}));CHECK(db.insert<"other">({10}));
    expect_error(db.replace<"plain">(99,{2,"oversized"}),ctdb::error::not_found);
    expect_error(db.replace<"plain">(1,{2,"oversized"}),ctdb::error::key_change);
    expect_error(db.replace<"plain">(1,{1,"oversized"}),ctdb::error::text_too_long);
    std::string_view borrowed;
    CHECK(db.get_table<"plain">().with_key(1,[&](auto row) {
        borrowed=row.v.substr(1);
        expect_error(db.replace<"plain">(1,row),ctdb::error::readers_active);
    }));
    CHECK(db.get_table<"other">().with_key(10,[&](auto) {
        expect_error(db.replace<"plain">(1,{1,"new"}),ctdb::error::readers_active);
    }));
    CHECK(db.replace<"plain">(1,{1,borrowed}));
    CHECK(db.get_table<"plain">().with_key(1,[](auto row){CHECK(row.v=="lpha");}));
}
void unique_dates() {
    using Dates=ctdb::sql::create_table<"CREATE TABLE dates(id INTEGER PRIMARY KEY,d DATE UNIQUE)">;
    ctdb::table<Dates::row_type,4> dates;
    CHECK(dates.insert({1,ctdb::date_value{0}}));
    expect_error(dates.insert({2,ctdb::date_value{0}}),ctdb::error::duplicate_key);
    CHECK(dates.with_unique<^^Dates::row_type::d>({0,ctdb::date_value{0}},[](auto row){CHECK(row.id==1);}));
    CHECK(dates.erase(1));CHECK(dates.insert({2,ctdb::date_value{0}}));
    CHECK(dates.insert({3,{}}));CHECK(dates.insert({4,{}}));
}
int main() {
    ctdb::database<Schema,4,4,4,4> memory;temporal_assignments(memory);
    char directory[]="/tmp/ctdb-audit-XXXXXX";CHECK(::mkdtemp(directory));
    auto const path=std::string(directory)+"/data.wal";
    {
        ctdb::transactional_database<Schema,8192,4,4,4,4> wal;
        CHECK(wal.create(path));CHECK(wal.begin());
        auto const invalid=std::numeric_limits<std::int64_t>::max();
        expect_error(wal.insert<"parent">({99,ctdb::time_value{invalid},{}}),ctdb::error::datetime_overflow);
        expect_error(wal.insert<"parent">({99,{},ctdb::timestamp_value{invalid}}),ctdb::error::datetime_overflow);
        expect_error(wal.insert<"parent">({99,{},ctdb::timestamp_value{ctdb::timestamp_maximum}}),ctdb::error::datetime_overflow);
        temporal_assignments(wal);
        expect_error(wal.replace<"parent">(1,{1,ctdb::time_value{invalid},{}}),ctdb::error::datetime_overflow);
        CHECK(wal.commit());invalid_sql_temporal(wal);CHECK(wal.close());CHECK(wal.open(path));
        CHECK(wal.get_table<"child">().size()==0);
        CHECK(wal.get_table<"relaxed">().with_key(1,[](auto row){CHECK(row.t.microseconds==1'000'000 && row.stamp.microseconds==1'000'000);}));
        CHECK(wal.close());
    }
    CHECK(::unlink(path.c_str())==0);CHECK(::rmdir(directory)==0);
    index_churn();utf8_edges();unconstrained_replacement();unique_dates();
}
