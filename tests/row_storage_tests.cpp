#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::print(stderr, "line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();}}while(false)
using Small=ctdb::sql::create_table<"CREATE TABLE small (id INTEGER PRIMARY KEY, label TEXT NOT NULL)",16>;
using Huge=ctdb::sql::create_table<"CREATE TABLE huge (id INTEGER PRIMARY KEY, label TEXT NOT NULL)",8192>;
using Alone=ctdb::sql::catalog<Small>;
using Together=ctdb::sql::catalog<Small,Huge>;
template<class S> using Insert=ctdb::sql::statement<"INSERT INTO small VALUES ($1,$2) RETURNING id,label",S>;
static_assert(sizeof(Insert<Alone>::workspace<128>)==sizeof(Insert<Together>::workspace<128>));
static_assert(sizeof(Insert<Together>::workspace<128>)<16000);
using NoReturn=ctdb::sql::statement<"INSERT INTO small VALUES ($1,$2)",Alone>;
using Ordered=ctdb::sql::statement<"SELECT id,label FROM small ORDER BY id",Alone>;
using Unordered=ctdb::sql::statement<"SELECT id,label FROM small",Alone>;
static_assert(sizeof(NoReturn::workspace<128>)<sizeof(Insert<Alone>::workspace<128>));
static_assert(sizeof(Unordered::workspace<128>)<sizeof(Ordered::workspace<128>));
static_assert(std::tuple_size_v<decltype(std::declval<Unordered::workspace<128>>().stages.current.scratch)> == 0);
static_assert(std::tuple_size_v<decltype(std::declval<Ordered::workspace<128>>().stages.current.scratch)> == 128);
struct Mixed {
    [[=ctdb::primary_key{}]] std::int32_t id;
    [[=ctdb::max_bytes{8}]] std::string_view tiny;
    [[=ctdb::max_bytes{2048}]] std::string_view large;
};
using Schema=ctdb::sql::catalog<ctdb::sql::relation<"mixed",Mixed>>;
using Codec=ctdb::detail::row_codec<Mixed>;
static_assert(sizeof(Codec::stored_type)<2200);
static_assert([] {
    const Mixed input{7,"eight888","roundtrip"};
    if (!Codec::validate(input)) return false;
    const auto stored=Codec::encode(input);
    const auto view=Codec::view(stored);
    return view.id==7 && view.tiny==input.tiny && view.large==input.large &&
        !Codec::validate({8,"too large","invalid"});
}());
using Aliases=ctdb::sql::query<"SELECT id AS other_id,tiny AS renamed,large FROM mixed",Schema>;
static_assert(ctdb::detail::text_capacity(ctdb::detail::members<Aliases::result_type>()[1])==8);
static_assert(ctdb::detail::text_capacity(ctdb::detail::members<Aliases::result_type>()[2])==2048);
static_assert(std::meta::annotations_of_with_type(ctdb::detail::members<Aliases::result_type>()[0],^^ctdb::primary_key).empty());
using Native=ctdb::select_ge<Mixed,^^Mixed::id,^^Mixed::tiny>;
static_assert(ctdb::detail::text_capacity(ctdb::detail::members<Native::result_type>()[0])==8);
using Chain=ctdb::sql::statement<"WITH first_rows AS (SELECT id,tiny AS renamed,large FROM mixed), second_rows AS (SELECT id,renamed AS final_text,large FROM first_rows) SELECT id,final_text,large FROM second_rows",Schema>;
using Add=ctdb::sql::statement<"INSERT INTO mixed VALUES ($1,$2,$3) RETURNING *",Schema>;
using Swap=ctdb::sql::statement<"UPDATE mixed SET tiny=large,large=tiny WHERE id=1 RETURNING *",Schema>;
struct Nullable {
    [[=ctdb::primary_key{}]] std::int32_t id;
    std::optional<bool> flag;
    std::optional<std::int64_t> number;
    [[=ctdb::max_bytes{2048}]] std::optional<std::string_view> text;
};
using NullableSchema=ctdb::sql::catalog<ctdb::sql::relation<"nullable",Nullable>>;
static_assert([] {
    using C=ctdb::detail::row_codec<Nullable>;
    for (auto flag : {std::optional<bool>{},std::optional<bool>{false},std::optional<bool>{true}}) {
        const auto stored=C::encode({1,flag,42,"text"});
        const auto row=C::view(stored);
        if(row.flag!=flag || row.number!=42 || row.text!="text") return false;
    }
    return true;
}());
void nullable_recovery(char const* path) {
    ctdb::transactional_database<NullableSchema,8192,8> db;
    allocation_probe::scope allocations;
    CHECK(db.create(path)); CHECK(db.begin());
    CHECK(db.insert<"nullable">({1,std::nullopt,std::nullopt,std::nullopt}));
    CHECK(db.insert<"nullable">({2,false,-42,""}));
    CHECK(db.insert<"nullable">({3,true,42,"live text"}));
    CHECK(db.commit());
    auto verify=[&] {
        CHECK(db.get_table<"nullable">().size()==3);
        CHECK(db.get_table<"nullable">().with_key(1,[](auto row){
            CHECK(!row.flag && !row.number && !row.text);
        }));
        CHECK(db.get_table<"nullable">().with_key(2,[](auto row){
            CHECK(row.flag==false && row.number==-42 && row.text=="");
        }));
        CHECK(db.get_table<"nullable">().with_key(3,[](auto row){
            CHECK(row.flag==true && row.number==42 && row.text=="live text");
        }));
    };
    CHECK(db.close()); CHECK(db.open(path)); verify(); // Replay transaction frames.
    CHECK(db.compact()); CHECK(db.close()); CHECK(db.open(path)); verify(); // Read base rows.
    CHECK(db.begin());
    CHECK(db.replace<"nullable">(1,{1,true,42,"live text"}));
    CHECK(db.replace<"nullable">(3,{3,std::nullopt,std::nullopt,std::nullopt}));
    CHECK(db.commit()); CHECK(db.close()); CHECK(db.open(path));
    CHECK(db.get_table<"nullable">().with_key(1,[](auto row){CHECK(row.flag==true && row.text=="live text");}));
    CHECK(db.get_table<"nullable">().with_key(3,[](auto row){CHECK(!row.flag && !row.number && !row.text);}));
    CHECK(db.close());
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path)==0);
}
int main(){
    std::print("workspace_alone={} workspace_unrelated={} mixed_stored={}\n", sizeof(Insert<Alone>::workspace<128>),sizeof(Insert<Together>::workspace<128>),sizeof(Codec::stored_type));
    std::print("no_return={} unordered={} ordered={}\n", sizeof(NoReturn::workspace<128>),sizeof(Unordered::workspace<128>),sizeof(Ordered::workspace<128>));
    {
        allocation_probe::scope allocations;
        ctdb::sql::mutation_detail::rowset<Mixed,2> rows;
        CHECK(rows.push({1,"short","longer"}));
        CHECK(rows.push(rows.at(0))); // Push a view backed by the same storage.
        CHECK(rows.size()==2 && rows.at(1).tiny=="short");
        unsigned visited{};rows.for_each([&](Mixed&&){++visited;});CHECK(visited==2);
        CHECK(rows.push({3,"short","longer"}).error()==ctdb::error::workspace_exhausted);
        rows.clear();CHECK(rows.size()==0);
        CHECK(rows.push({3,"too large","ok"}).error()==ctdb::error::text_too_long);
        CHECK(rows.size()==0);CHECK(rows.push({4,"reuse","ok"}));
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    {
        ctdb::table<Mixed,1> table;CHECK(table.insert({1,"rvalue","visitor"}));
        unsigned visited{};table.for_each([&](Mixed&&){++visited;});CHECK(visited==1);
    }
    {
        std::array<unsigned char,4096> bytes{};
        ctdb::detail::disk::byte_writer writer{bytes};
        const Mixed original{-7,"tiny","decoded"};
        ctdb::detail::disk::write_row(writer,original);
        Codec::stored_type storage{};Mixed decoded{};
        ctdb::detail::disk::byte_reader reader{std::span(bytes).first(writer.position)};
        CHECK(ctdb::detail::disk::read_row(reader,storage,decoded));
        CHECK(decoded.id==-7 && decoded.tiny=="tiny" && decoded.large=="decoded");
        const auto owned_view=Codec::view(storage);
        CHECK(owned_view.id==decoded.id && owned_view.tiny==decoded.tiny && owned_view.large==decoded.large);
        decoded={99,"sentinel","unchanged"};
        ctdb::detail::disk::byte_reader truncated{std::span(bytes).first(writer.position-1)};
        CHECK(!ctdb::detail::disk::read_row(truncated,storage,decoded));
        CHECK(decoded.id==99 && decoded.tiny=="sentinel" && decoded.large=="unchanged");
    }
    char dir[]="/dev/shm/ctdb-row-storage-XXXXXX";CHECK(::mkdtemp(dir));const auto path=std::string(dir)+"/wal";
    ctdb::transactional_database<Schema,8192,8> db;CHECK(db.create(path));
    Add::workspace<2> add;Swap::workspace<2> swap;Chain::workspace<2> chain;
    std::string big(2048,'x');
    {
        allocation_probe::scope allocations;
        CHECK(Add{}.execute(db,{.p1=1,.p2="left",.p3="right"},add,[](auto){}));
        CHECK(Add{}.execute(db,{.p1=2,.p2="eight888",.p3=big},add,[](auto){}));
        CHECK(Swap{}.execute(db,{},swap,[](auto row){CHECK(row.tiny=="right" && row.large=="left");}));
        unsigned count{};
        CHECK(Chain{}.execute(db,{},chain,[&](auto row){
            ++count;
            if(row.id==1)CHECK(row.final_text=="right" && row.large=="left");
            else CHECK(row.id==2 && row.final_text=="eight888" && row.large==big);
        }));
        CHECK(count==2);
        using Sorted=ctdb::sql::statement<"SELECT id,tiny FROM mixed ORDER BY id DESC",Schema>;
        Sorted::workspace<2> sorted;
        int expected=2;
        CHECK(Sorted{}.execute(db,{},sorted,[&](auto row){CHECK(row.id==expected--);}));
        CHECK(expected==0);
        using TooSmall=ctdb::sql::statement<"SELECT tiny,large FROM mixed",Schema>;
        TooSmall::workspace<1> small;
        const auto failed=TooSmall{}.execute(db,{},small,[](auto){CHECK(false);});
        CHECK(!failed && failed.error().record==ctdb::error::workspace_exhausted);
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(db.close());CHECK(db.open(path));CHECK(db.get_table<"mixed">().with_key(1,[](auto row){CHECK(row.tiny=="right" && row.large=="left");}));
    CHECK(db.close());CHECK(::unlink(path.c_str())==0);nullable_recovery(path.c_str());CHECK(::rmdir(dir)==0);
}
