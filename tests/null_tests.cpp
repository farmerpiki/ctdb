#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do { if(!(__VA_ARGS__)) {std::print(stderr, "NULL line {}: {}\n", __LINE__,#__VA_ARGS__);std::abort();} } while(false)
using Items=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, amount INTEGER NULL, flag BOOLEAN, label TEXT DEFAULT NULL, backup TEXT DEFAULT 'fallback', parent INTEGER REFERENCES items(id))",32>;
using Schema=ctdb::sql::catalog<Items>;
using Row=Items::row_type;
using DB=ctdb::database<Schema,32>;
using WAL=ctdb::transactional_database<Schema,8192,32>;
template<ctdb::sql::fixed_string SQL> using Q=ctdb::sql::query<SQL,Schema>;
static_assert(std::same_as<decltype(Row::amount),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Row::label),std::optional<std::string_view>>);
static_assert(std::same_as<decltype(Row::id),std::int32_t>);
using NullableFingerprint=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT)",32>;
using RequiredFingerprint=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT NOT NULL)",32>;
using BudgetFingerprint=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT)",33>;
static_assert(ctdb::detail::disk::schema_id<ctdb::sql::catalog<NullableFingerprint>>() != ctdb::detail::disk::schema_id<ctdb::sql::catalog<RequiredFingerprint>>());
static_assert(ctdb::detail::disk::schema_id<ctdb::sql::catalog<NullableFingerprint>>() != ctdb::detail::disk::schema_id<ctdb::sql::catalog<BudgetFingerprint>>());
constexpr std::array<Row,5> seed{{
    {1,{}, {}, {},"first",{}}, {2,0,false,"","second",1},
    {3,10,true,"Alpha","third",1}, {4,20,{},"beta",{},{}}, {5,{},true,{}, {},{}}
}};
template<class Engine> void fill(Engine& db) {for(auto const& row:seed) CHECK(db.template insert<"items">(row));}
template<class Query,class Engine,std::size_t N> void ids(Engine const& db,std::array<int,N> expected,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,32> scratch;
    std::size_t seen{};
    CHECK(Query{}.execute(db.view(),params,[&](auto row) {
        if constexpr(N) {CHECK(seen<N);CHECK(row.id==expected[seen]);} else CHECK(false);
        ++seen;
    },scratch)); CHECK(seen==N);
}
template<class Engine> void queries(Engine const& db) {
    ids<Q<"SELECT id FROM items WHERE amount IS NULL ORDER BY id">>(db,std::array{1,5});
    ids<Q<"SELECT id FROM items WHERE amount IS NOT NULL ORDER BY id">>(db,std::array{2,3,4});
    ids<Q<"SELECT id FROM items WHERE id IS NULL ORDER BY id">>(db,std::array<int,0>{});
    ids<Q<"SELECT id FROM items WHERE amount = NULL ORDER BY id">>(db,std::array<int,0>{});
    ids<Q<"SELECT id FROM items WHERE NOT(amount = NULL) ORDER BY id">>(db,std::array<int,0>{});
    ids<Q<"SELECT id FROM items WHERE amount IN (10,NULL) ORDER BY id">>(db,std::array{3});
    ids<Q<"SELECT id FROM items WHERE amount NOT IN (10,NULL) ORDER BY id">>(db,std::array<int,0>{});
    ids<Q<"SELECT id FROM items WHERE amount NOT BETWEEN 5 AND 15 ORDER BY id">>(db,std::array{2,4});
    ids<Q<"SELECT id FROM items WHERE flag IS NOT TRUE ORDER BY id">>(db,std::array{1,2,4});
    ids<Q<"SELECT id FROM items WHERE flag IS UNKNOWN ORDER BY id">>(db,std::array{1,4});
    ids<Q<"SELECT id FROM items WHERE NOT flag ORDER BY id">>(db,std::array{2});
    ids<Q<"SELECT id FROM items WHERE flag OR amount=20 ORDER BY id">>(db,std::array{3,4,5});
    ids<Q<"SELECT id FROM items WHERE NOT(flag AND amount=20) ORDER BY id">>(db,std::array{2,3});
    ids<Q<"SELECT id FROM items WHERE label NOT LIKE 'A%' ORDER BY id">>(db,std::array{2,4});
    ids<Q<"SELECT id FROM items WHERE label LIKE NULL ORDER BY id">>(db,std::array<int,0>{});
    using Param=Q<"SELECT id FROM items WHERE amount=$1 ORDER BY id">;
    static_assert(std::same_as<decltype(Param::parameters::p1),std::optional<std::int32_t>>);
    ids<Param>(db,std::array{3},{10}); ids<Param>(db,std::array<int,0>{},{std::nullopt});
    ids<Q<"SELECT id FROM items WHERE label LIKE $1 ORDER BY id">>(db,std::array{3},{"A%"});
    ids<Q<"SELECT id FROM items WHERE label LIKE $1 ORDER BY id">>(db,std::array<int,0>{},{std::nullopt});
    ids<Q<"SELECT a.id FROM items a JOIN items b ON a.parent=b.id ORDER BY a.id">>(db,std::array{2,3});
    ids<Q<"SELECT a.id FROM items a JOIN items b ON a.amount=b.amount ORDER BY a.id">>(db,std::array{2,3,4});
    ids<Q<"SELECT id FROM items WHERE amount IS DISTINCT FROM NULL ORDER BY id">>(db,std::array{2,3,4});
    ids<Q<"SELECT id FROM items WHERE amount IS NOT DISTINCT FROM NULL ORDER BY id">>(db,std::array{1,5});
    ids<Q<"SELECT id FROM items WHERE amount IS DISTINCT FROM 10 ORDER BY id">>(db,std::array{1,2,4,5});
    using Filter=Q<"SELECT COUNT(*) FILTER(WHERE flag IS UNKNOWN) AS n FROM items HAVING COUNT(*) FILTER(WHERE flag IS UNKNOWN)=2">;
    int filtered{};CHECK(Filter{}.execute(db.view(),{},[&](auto r){++filtered;CHECK(r.n==2);}));CHECK(filtered==1);
    ids<Q<"SELECT a.id FROM items a JOIN items b ON a.id=b.parent ORDER BY a.id">>(db,std::array{1,1});
    using Stats=Q<"SELECT COUNT(*) AS total,COUNT(amount) AS n,SUM(amount) AS s,MIN(amount) AS lo,MAX(amount) AS hi,BOOL_AND(flag) AS all_flags,BOOL_OR(flag) AS any_flag,BIT_OR(amount) AS bits FROM items HAVING COUNT(amount)=3">;
    int seen{};CHECK(Stats{}.execute(db.view(),{},[&](auto r){++seen;CHECK(r.total==5 && r.n==3 && r.s==30 && r.lo==0 && r.hi==20 && r.all_flags==false && r.any_flag==true && r.bits==30);}));CHECK(seen==1);
    using Empty=Q<"SELECT COUNT(amount) AS n,SUM(amount) AS s FROM items WHERE amount IS NULL HAVING SUM(amount) IS NULL">;
    CHECK(Empty{}.execute(db.view(),{},[](auto r){CHECK(r.n==0 && !r.s);}));
    using Group=Q<"SELECT flag,COUNT(amount) AS n FROM items GROUP BY flag ORDER BY flag NULLS FIRST">;
    std::array<Group::workspace_type,8> scratch;seen=0;
    CHECK(Group{}.execute(db.view(),{},[&](auto r){if(seen==0)CHECK(!r.flag && r.n==1);else CHECK(r.flag==(seen==2) && r.n==1);++seen;},scratch));CHECK(seen==3);
    using Distinct=Q<R"(SELECT DISTINCT label FROM items ORDER BY label COLLATE "C" NULLS LAST)">;
    std::array<Distinct::workspace_type,8> distinct;seen=0;
    CHECK(Distinct{}.execute(db.view(),{},[&](auto r){if(seen==3)CHECK(!r.label);else CHECK(r.label.has_value());++seen;},distinct));CHECK(seen==4);
}
void storage() {
    DB db;fill(db);queries(db);
    unsigned joined{};
    ctdb::indexed_join<^^Row::parent,^^Row::id>{}.for_each(db.get_table<"items">(),db.get_table<"items">(),[&](auto left,auto right){CHECK(left.parent==right.id);++joined;});
    CHECK(joined==2);
    CHECK(db.erase<"items">(1).error()==ctdb::error::referenced_row);
    CHECK(db.insert<"items">({6,{}, {},{}, {},99}).error()==ctdb::error::foreign_key_violation);
    CHECK(db.insert<"items">({6,{}, {},{}, {},{}})); CHECK(db.erase<"items">(6));
    CHECK(db.replace<"items">(3,{3,10,true,"Alpha","third",{}}));
    // Borrow both source fields, then overwrite their original storage together.
    Row borrowed{}; CHECK(db.get_table<"items">().with_key(3,[&](auto r){borrowed=r;}));
    std::swap(borrowed.label,borrowed.backup);CHECK(db.replace<"items">(3,borrowed));
    CHECK(db.get_table<"items">().with_key(3,[](auto r){CHECK(r.label=="third" && r.backup=="Alpha");}));
    borrowed.label=std::string_view("012345678901234567890123456789012");
    CHECK(db.replace<"items">(3,borrowed).error()==ctdb::error::text_too_long);
    borrowed.label=std::nullopt;borrowed.backup="";CHECK(db.replace<"items">(3,borrowed));
    CHECK(db.get_table<"items">().with_key(3,[](auto r){CHECK(!r.label && r.backup && r.backup->empty());}));
}
template<ctdb::sql::fixed_string SQL,class Action> void statement(WAL& db,Action action) {
    using S=ctdb::sql::statement<SQL,Schema>;typename S::template workspace<32> work;
    auto const result=S{}.execute(db,{},work,action);
    if(!result) std::print(stderr, "failed SQL: {} record={} storage={}\n", SQL.view(),result.error().record ? int(*result.error().record) : -1,result.error().storage ? int(*result.error().storage) : -1);
    CHECK(result);
}
void persistence(char const* snapshot_path,char const* wal_path) {
    ctdb::persistent_database<Schema,32> snapshot;fill(snapshot);
    CHECK(snapshot.checkpoint(snapshot_path)); CHECK(snapshot.erase<"items">(5));
    CHECK(snapshot.restore(snapshot_path));queries(snapshot);
    WAL db;CHECK(db.create(wal_path));CHECK(db.begin());fill(db);CHECK(db.commit());
    CHECK(db.close());CHECK(db.open(wal_path));queries(db);
    CHECK(db.begin());CHECK(db.replace<"items">(5,{5,99,false,"changed",{}, {}}));CHECK(db.rollback());queries(db);
    statement<"INSERT INTO items (id) VALUES (6) RETURNING *">(db,[](auto r){CHECK(r.id==6 && !r.amount && !r.flag && !r.label && r.backup=="fallback" && !r.parent);});
    statement<"UPDATE items SET amount=amount+1,label=NULL,backup=DEFAULT WHERE id=6 RETURNING *">(db,[](auto r){CHECK(!r.amount && !r.label && r.backup=="fallback");});
    statement<"UPDATE items SET amount=10,flag=true,label='' WHERE id=6 RETURNING *">(db,[](auto r){CHECK(r.amount==10 && r.flag==true && r.label && r.label->empty());});
    statement<"INSERT INTO items(id,amount) VALUES(6,NULL) ON CONFLICT(id) DO UPDATE SET amount=excluded.amount,label=DEFAULT RETURNING *">(db,[](auto r){CHECK(!r.amount && !r.label);} );
    statement<"WITH changed AS (UPDATE items SET label=NULL WHERE id=6 RETURNING *) SELECT * FROM changed">(db,[](auto r){CHECK(r.id==6 && !r.amount && !r.label);} );
    statement<"WITH totals AS (SELECT SUM(amount) AS amount FROM items WHERE amount IS NULL) UPDATE items SET amount=NULL WHERE id=6 RETURNING amount">(db,[](auto r){CHECK(!r.amount);} );
    using Param=ctdb::sql::statement<"UPDATE items SET label=$1,amount=$2 WHERE id=6 RETURNING *",Schema>;
    Param::workspace<1> work; CHECK(Param{}.execute(db,{"ok",42},work,[](auto r){CHECK(r.label=="ok" && r.amount==42);}));
    CHECK(Param{}.execute(db,{std::nullopt,std::nullopt},work,[](auto r){CHECK(!r.label && !r.amount);}));
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(wal_path));
    CHECK(db.get_table<"items">().with_key(6,[](auto r){CHECK(!r.amount && !r.label && r.flag==true);}));
    CHECK(db.close());
}
// Corrupt presence tags and truncated values must fail without publishing a row.
void decoding() {
    struct input {
        std::array<unsigned char,32> bytes{};std::size_t size{},position{};bool good=true;
        unsigned char byte(){if(position==size){good=false;return 0;}return bytes[position++];}
        std::uint64_t number(std::uint64_t=0,unsigned n=8){std::uint64_t v{};for(unsigned i=0;i<n;++i)v|=std::uint64_t(byte())<<(i*8);return v;}
    } in;
    std::optional<int> value{12};in.bytes[0]=2;in.size=1;
    CHECK(!ctdb::detail::disk::read_value<std::optional<int>>(in,value));
    in={};in.bytes[0]=1;in.size=2;CHECK(!ctdb::detail::disk::read_value<std::optional<int>>(in,value));
    using Codec=ctdb::detail::row_codec<Row>;Codec::stored_type stored;Row published{99,42,true,"unchanged",{}, {}};
    in={};in.size=4;CHECK(!ctdb::detail::disk::read_row(in,stored,published));CHECK(published.id==99 && published.label=="unchanged");
    std::array<unsigned char,256> bytes{};
    for (auto row:seed) {
        ctdb::detail::disk::byte_writer out{bytes};ctdb::detail::disk::write_row(out,row);CHECK(out.good);
        for(std::size_t size=0;size<out.position;++size) {
            ctdb::detail::disk::byte_reader input{std::span(bytes).first(size)};
            CHECK(!ctdb::detail::disk::read_row(input,stored,published));CHECK(published.id==99 && published.label=="unchanged");
        }
        auto const original=bytes[4];
        for(unsigned tag=2;tag<256;++tag) {
            bytes[4]=static_cast<unsigned char>(tag);
            ctdb::detail::disk::byte_reader input{std::span(bytes).first(out.position)};
            CHECK(!ctdb::detail::disk::read_row(input,stored,published));CHECK(published.id==99);
        }
        bytes[4]=original;
        ctdb::detail::disk::byte_reader input{std::span(bytes).first(out.position)};Row restored{};
        CHECK(ctdb::detail::disk::read_row(input,stored,restored));
        CHECK(restored.id==row.id && restored.amount==row.amount && restored.flag==row.flag && restored.label==row.label && restored.backup==row.backup && restored.parent==row.parent);
    }
}
void insert_select(char const* path) {
    using Table=ctdb::sql::create_table<"CREATE TABLE copies(id SERIAL PRIMARY KEY,amount INTEGER,label TEXT)",16>;
    using Catalog=ctdb::sql::catalog<Table>;
    ctdb::transactional_database<Catalog,4096,16> db;CHECK(db.create(path));
    using Insert=ctdb::sql::statement<"INSERT INTO copies(amount,label) VALUES(NULL,'borrowed'),(42,NULL) RETURNING *",Catalog>;
    Insert::workspace<2> insert;CHECK(Insert{}.execute(db,{},insert,[](auto){}));
    using Copy=ctdb::sql::statement<"WITH selected AS(SELECT amount,label FROM copies WHERE id=1) INSERT INTO copies(amount,label) SELECT amount,label FROM selected RETURNING *",Catalog>;
    Copy::workspace<1> copy;CHECK(Copy{}.execute(db,{},copy,[](auto r){CHECK(r.id==3 && !r.amount && r.label=="borrowed");}));
    using Aggregate=ctdb::sql::statement<"WITH stats AS(SELECT MIN(amount) AS amount FROM copies WHERE amount IS NULL) INSERT INTO copies(amount) SELECT amount FROM stats RETURNING *",Catalog>;
    Aggregate::workspace<1> aggregate;CHECK(Aggregate{}.execute(db,{},aggregate,[](auto r){CHECK(r.id==4 && !r.amount && !r.label);}));
    using Lift=ctdb::sql::statement<"INSERT INTO copies(amount) SELECT id FROM copies WHERE id=2 RETURNING *",Catalog>;
    Lift::workspace<1> lift;CHECK(Lift{}.execute(db,{},lift,[](auto r){CHECK(r.id==5 && r.amount==2 && !r.label);}));
    using Overflow=ctdb::sql::statement<"UPDATE copies SET amount=amount+2147483647 RETURNING *",Catalog>;
    Overflow::workspace<16> overflow;auto const result=Overflow{}.execute(db,{},overflow,[](auto){CHECK(false);});
    CHECK(!result && result.error().record==ctdb::error::numeric_overflow);
    CHECK(db.get_table<"copies">().with_key(2,[](auto r){CHECK(r.amount==42);}));
    using Delete=ctdb::sql::statement<"WITH removed AS(DELETE FROM copies WHERE amount IS NULL RETURNING *) SELECT id,label FROM removed ORDER BY id",Catalog>;
    Delete::workspace<16> removed;unsigned count{};CHECK(Delete{}.execute(db,{},removed,[&](auto r){CHECK(r.id==1 || r.id==3 || r.id==4);++count;}));CHECK(count==3);
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));CHECK(db.get_table<"copies">().size()==2);CHECK(db.close());
}
int main() {
    char dir[]="/dev/shm/ctdb-nulls-XXXXXX";CHECK(::mkdtemp(dir));
    std::array<char,256> snapshot{},wal{};
    CHECK(ctdb::detail::disk::c_string(snapshot, {dir, "/snapshot"}));CHECK(ctdb::detail::disk::c_string(wal, {dir, "/wal"}));
    {allocation_probe::scope count;storage();decoding();persistence(snapshot.data(),wal.data());CHECK(::unlink(wal.data())==0);insert_select(wal.data());}
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(snapshot.data())==0);CHECK(::unlink(wal.data())==0);CHECK(::rmdir(dir)==0);
    std::print("nullable storage, SQL, snapshots and WAL: passed; zero measured allocations\n");
}
