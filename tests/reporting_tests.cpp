#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"

using Events = ctdb::sql::create_table<"CREATE TABLE events (id BIGINT PRIMARY KEY, bucket BIGINT NOT NULL, amount INTEGER NOT NULL, enabled BOOLEAN NOT NULL, tag TEXT NOT NULL)",16>;
using Summary = ctdb::sql::create_table<"CREATE TABLE summary (id BIGINT PRIMARY KEY, n BIGINT NOT NULL)">;
using Schema = ctdb::sql::catalog<Events,Summary>;
template<ctdb::sql::fixed_string SQL> using Query = ctdb::sql::query<SQL,Schema>;
using Filtered = Query<"SELECT COUNT(*) AS n, COUNT(*) FILTER (WHERE enabled) AS yes, COUNT(*) FILTER (WHERE NOT enabled) AS no, COUNT(id) FILTER (WHERE id=1) AS first FROM events">;
using ParameterFilter = Query<"SELECT COUNT(*) FILTER(WHERE amount>$1) AS n,COUNT(*) FILTER(WHERE id>$2) AS ids FROM events HAVING COUNT(*) FILTER(WHERE amount>$1)>$3">;
using TextFilter = Query<"SELECT COUNT(*) FILTER(WHERE e.tag='o''k' OR e.tag=$1) AS n FROM events e HAVING COUNT(*) FILTER(WHERE tag='o''k' OR tag=$1)>2">;
static_assert(std::same_as<decltype(ParameterFilter::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(ParameterFilter::parameters::p2),std::optional<std::int64_t>>);
static_assert(std::same_as<decltype(ParameterFilter::parameters::p3),std::optional<std::int64_t>>);
using Point = Query<"SELECT COUNT(*) AS n, COUNT(*) FILTER (WHERE id=2) AS selected FROM events WHERE id=1">;
using AllAggregates = Query<"SELECT bucket,COUNT(*) FILTER (WHERE enabled) AS n,SUM(amount) FILTER (WHERE enabled) AS total,MIN(amount) FILTER (WHERE enabled) AS lo,MAX(amount) FILTER (WHERE enabled) AS hi,BOOL_AND(enabled) FILTER (WHERE enabled) AS all_on,EVERY(enabled) FILTER (WHERE enabled) AS every_on,BOOL_OR(enabled) FILTER (WHERE enabled) AS any_on,BIT_AND(amount) FILTER (WHERE enabled) AS band,BIT_OR(amount) FILTER (WHERE enabled) AS bor,BIT_XOR(amount) FILTER (WHERE enabled) AS bxor FROM events GROUP BY bucket ORDER BY bucket">;
using GroupHaving = Query<"SELECT bucket,SUM(amount) AS total,COUNT(*) AS n FROM events WHERE amount >= $1 GROUP BY bucket HAVING SUM(amount) >= $2 AND COUNT(*) BETWEEN 1 AND $3 ORDER BY bucket">;
using HavingFilter = Query<"SELECT e.bucket,COUNT(*) FILTER (WHERE e.enabled) AS n FROM events e GROUP BY e.bucket HAVING COUNT(*) FILTER (WHERE enabled) > 0 ORDER BY e.bucket">;
using HiddenCount = Query<"SELECT bucket FROM events GROUP BY bucket HAVING COUNT(*) > $1 ORDER BY bucket">;
using HiddenColumnCount = Query<"SELECT bucket FROM events GROUP BY bucket HAVING COUNT(amount) > 1 AND bucket >= 2 ORDER BY bucket">;
using HiddenCountRight = Query<"SELECT bucket,COUNT(*) FILTER (WHERE enabled) AS n FROM events GROUP BY bucket HAVING COUNT(*) FILTER (WHERE enabled) < COUNT(*) ORDER BY bucket">;
using SparseGroups = Query<"SELECT bucket FROM events GROUP BY bucket HAVING bucket IN (1,3) ORDER BY bucket">;
using Page = Query<"SELECT bucket FROM events GROUP BY bucket HAVING COUNT(*) > 1 ORDER BY bucket LIMIT $1 OFFSET $2">;
using Global = Query<"SELECT COUNT(*) AS n FROM events HAVING COUNT(*) > $1">;
using GlobalEmpty = Query<"SELECT SUM(amount) AS total FROM events WHERE FALSE HAVING COUNT(*) = 0">;
using EmptyGroups = Query<"SELECT bucket FROM events WHERE FALSE GROUP BY bucket HAVING COUNT(*)=0">;
using GroupOnly = Query<"SELECT bucket FROM events GROUP BY bucket HAVING TRUE ORDER BY bucket">;
using UnknownNot = Query<"SELECT SUM(amount) FILTER (WHERE FALSE) AS total FROM events HAVING NOT (SUM(amount) FILTER (WHERE FALSE) = 0)">;
using UnknownAnd = Query<"SELECT SUM(amount) FILTER (WHERE FALSE) AS total FROM events HAVING NOT (SUM(amount) FILTER (WHERE FALSE) = 0 AND FALSE)">;
using UnknownOr = Query<"SELECT SUM(amount) FILTER (WHERE FALSE) AS total FROM events HAVING SUM(amount) FILTER (WHERE FALSE) = 0 OR TRUE">;
using UnknownAndTrue = Query<"SELECT SUM(amount) FILTER (WHERE FALSE) AS total FROM events HAVING SUM(amount) FILTER (WHERE FALSE) = 0 AND TRUE">;
using UnknownOrFalse = Query<"SELECT SUM(amount) FILTER (WHERE FALSE) AS total FROM events HAVING SUM(amount) FILTER (WHERE FALSE) = 0 OR FALSE">;
using NullTest = Query<"SELECT bucket,SUM(amount) FILTER (WHERE enabled) AS total FROM events GROUP BY bucket HAVING SUM(amount) FILTER (WHERE enabled) IS NULL ORDER BY bucket">;
using NotNull = Query<"SELECT bucket,SUM(amount) FILTER (WHERE enabled) AS total FROM events GROUP BY bucket HAVING SUM(amount) FILTER (WHERE enabled) IS NOT NULL ORDER BY bucket">;
using BoolUnknown = Query<"SELECT bucket,BOOL_AND(enabled) FILTER (WHERE enabled) AS flag FROM events GROUP BY bucket HAVING BOOL_AND(enabled) FILTER (WHERE enabled) IS UNKNOWN ORDER BY bucket">;
using BoolNotTrue = Query<"SELECT bucket,BOOL_AND(enabled) FILTER (WHERE enabled) AS flag FROM events GROUP BY bucket HAVING BOOL_AND(enabled) FILTER (WHERE enabled) IS NOT TRUE ORDER BY bucket">;
using BoolTrue = Query<"SELECT bucket,BOOL_AND(enabled) FILTER (WHERE enabled) AS flag FROM events GROUP BY bucket HAVING BOOL_AND(enabled) FILTER (WHERE enabled) IS TRUE ORDER BY bucket">;
using BoolFalse = Query<"SELECT bucket,BOOL_OR(enabled) AS flag FROM events GROUP BY bucket HAVING BOOL_OR(enabled) IS FALSE ORDER BY bucket">;
using BareBool = Query<"SELECT bucket,BOOL_AND(enabled) AS flag FROM events GROUP BY bucket HAVING NOT BOOL_AND(enabled) ORDER BY bucket">;
using Asc = Query<"SELECT bucket,SUM(amount) FILTER (WHERE enabled) AS total FROM events GROUP BY bucket ORDER BY total, bucket">;
using Desc = Query<"SELECT bucket,SUM(amount) FILTER (WHERE enabled) AS total FROM events GROUP BY bucket ORDER BY total DESC, bucket">;
using AscFirst = Query<"SELECT bucket,SUM(amount) FILTER (WHERE enabled) AS total FROM events GROUP BY bucket ORDER BY total ASC NULLS FIRST, bucket">;
using DescLast = Query<"SELECT bucket,SUM(amount) FILTER (WHERE enabled) AS total FROM events GROUP BY bucket ORDER BY total DESC NULLS LAST, bucket">;
using PlainNulls = Query<"SELECT DISTINCT bucket FROM events ORDER BY bucket DESC NULLS LAST">;
using Join = Query<"SELECT a.bucket,COUNT(*) FILTER (WHERE a.enabled AND b.enabled) AS n FROM events a JOIN events b ON a.bucket=b.bucket GROUP BY a.bucket HAVING COUNT(*) FILTER (WHERE a.enabled AND b.enabled) > 0 ORDER BY a.bucket">;
using HavingBoth = Query<"SELECT bucket,SUM(amount) AS total,COUNT(*) AS n FROM events GROUP BY bucket HAVING SUM(amount) > COUNT(*) ORDER BY bucket">;
using Insert = ctdb::sql::statement<"INSERT INTO summary (id,n) SELECT bucket,COUNT(*) FILTER (WHERE enabled) AS n FROM events GROUP BY bucket HAVING COUNT(*) FILTER (WHERE enabled)>0 RETURNING id,n",Schema>;
using CTE = ctdb::sql::statement<"WITH counts AS (SELECT bucket,COUNT(*) FILTER (WHERE enabled) AS n FROM events GROUP BY bucket HAVING COUNT(*)>1) SELECT bucket,n FROM counts ORDER BY bucket",Schema>;
static_assert(!Filtered::uses_primary_key_lookup && Point::uses_primary_key_lookup);
static_assert(!Filtered::needs_workspace && AllAggregates::needs_workspace);
static_assert(std::same_as<decltype(GroupHaving::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(GroupHaving::parameters::p2),std::optional<std::int64_t>>);
static_assert(std::same_as<decltype(GroupHaving::parameters::p3),std::optional<std::int64_t>>);
static_assert(std::same_as<decltype(HiddenCount::parameters::p1),std::optional<std::int64_t>>);
static_assert(ctdb::detail::members<HiddenCount::result_type>().size()==1);
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "reporting line {}: {}\n", __LINE__,#__VA_ARGS__); } } while(false)
constexpr std::array<Events::row_type,6> seed{{
    {1,1,5,true,"a"},{2,1,-2,false,"o'k"},{3,2,8,true,"b"},{4,2,0,false,"o'k"},{5,3,7,false,"z"},{6,4,9,false,""}
}};
struct fixture {
    ctdb::table<Events::row_type,8> events;
    ctdb::table<Summary::row_type,8> summary;
    fixture() { for(auto row:seed) CHECK(events.insert(row)); }
    auto view() const { return ctdb::sql::bind<Schema>(events,summary); }
};
template<class Q,std::size_t N,class Database>
void keys(Database const& db,std::array<int,N> expected,typename Q::parameters params={}) {
    std::array<typename Q::workspace_type,64> scratch;
    std::size_t seen{};
    CHECK(Q{}.execute(db,params,[&](auto const& row) {
        if constexpr (N==0) CHECK(false);
        else {
            CHECK(seen<N);
            if(seen<N) CHECK(row.bucket==expected[seen]);
        }
        ++seen;
    },scratch));
    CHECK(seen==N);
}
template<class Q,class Database> void null_global(Database const& db,bool expected) {
    unsigned seen{};
    CHECK(Q{}.execute(db,[&](auto row) { CHECK(!row.total); ++seen; }));
    CHECK(seen==unsigned(expected));
}
void exercise() {
    fixture f; auto db=f.view();
    unsigned seen{};
    CHECK(Filtered{}.execute(db,[&](auto row) { CHECK(row.n==6 && row.yes==2 && row.no==4 && row.first==1); ++seen; }));
    CHECK(seen==1);
    CHECK(Point{}.execute(db,[](auto row) { CHECK(row.n==1 && row.selected==0); }));
    seen=0;
    CHECK(ParameterFilter{}.execute(db,{.p1=5,.p2=3,.p3=2},[&](auto row) { CHECK(row.n==3 && row.ids==3); ++seen; }));
    CHECK(seen==1);
    CHECK(ParameterFilter{}.execute(db,{.p1=5,.p2=3,.p3=3},[](auto) { CHECK(false); }));
    seen=0;
    CHECK(TextFilter{}.execute(db,{.p1="z"},[&](auto row) { CHECK(row.n==3); ++seen; }));
    CHECK(seen==1);

    std::array<AllAggregates::workspace_type,8> scratch;
    seen=0;
    CHECK(AllAggregates{}.execute(db,[&](auto row) {
        CHECK(row.bucket==static_cast<std::int64_t>(++seen));
        if(row.bucket<=2) {
            auto value=row.bucket==1?5:8;
            CHECK(row.n==1 && row.total==value && row.lo==value && row.hi==value);
            CHECK(row.all_on==true && row.every_on==true && row.any_on==true);
            CHECK(row.band==value && row.bor==value && row.bxor==value);
        } else CHECK(row.n==0 && !row.total && !row.lo && !row.hi && !row.all_on && !row.every_on && !row.any_on && !row.band && !row.bor && !row.bxor);
        auto blocked=f.events.erase(1);
        CHECK(!blocked && blocked.error()==ctdb::error::readers_active);
    },scratch));
    CHECK(seen==4);
    keys<GroupHaving>(db,std::array{2,4},{.p1=-2,.p2=8,.p3=2});
    keys<HavingFilter>(db,std::array{1,2});
    keys<HiddenCount>(db,std::array{1,2},{.p1=1});
    keys<HiddenCount>(db,std::array<int,0>{},{.p1=2});
    keys<HiddenColumnCount>(db,std::array{2});
    keys<HiddenCountRight>(db,std::array{1,2,3,4});
    keys<SparseGroups>(db,std::array{1,3});
    keys<Page>(db,std::array{2},{.p1=1,.p2=1});
    keys<GroupOnly>(db,std::array{1,2,3,4});
    keys<EmptyGroups>(db,std::array<int,0>{});
    keys<NullTest>(db,std::array{3,4});
    keys<NotNull>(db,std::array{1,2});
    keys<BoolUnknown>(db,std::array{3,4});
    keys<BoolNotTrue>(db,std::array{3,4});
    keys<BoolTrue>(db,std::array{1,2});
    keys<BoolFalse>(db,std::array{3,4});
    keys<BareBool>(db,std::array{1,2,3,4});
    keys<Asc>(db,std::array{1,2,3,4});
    keys<Desc>(db,std::array{3,4,2,1});
    keys<AscFirst>(db,std::array{3,4,1,2});
    keys<DescLast>(db,std::array{2,1,3,4});
    keys<PlainNulls>(db,std::array{4,3,2,1});
    keys<Join>(db,std::array{1,2});
    keys<HavingBoth>(db,std::array{1,2,3,4});
    seen=0;
    CHECK(Global{}.execute(db,{.p1=5},[&](auto row) { CHECK(row.n==6); ++seen; }));
    CHECK(seen==1);
    CHECK(Global{}.execute(db,{.p1=6},[](auto) { CHECK(false); }));
    null_global<GlobalEmpty>(db,true);
    null_global<UnknownNot>(db,false);
    null_global<UnknownAnd>(db,true);
    null_global<UnknownOr>(db,true);
    null_global<UnknownAndTrue>(db,false);
    null_global<UnknownOrFalse>(db,false);
    std::array<HiddenCount::workspace_type,5> small;
    auto failed=HiddenCount{}.execute(db,{.p1=99},[](auto) { CHECK(false); },small);
    CHECK(!failed && failed.error()==ctdb::error::workspace_exhausted);
    CHECK(Page{}.execute(db,{.p1=0,.p2=0},[](auto) { CHECK(false); }));
    auto invalid=Page{}.execute(db,{.p1=1,.p2=-1},[](auto) { CHECK(false); });
    CHECK(!invalid && invalid.error()==ctdb::error::invalid_pagination);
    // Changes to filter inputs affect only their aggregates, not group membership.
    CHECK(f.events.replace(1,{1,1,5,false,"a"}));
    keys<HavingFilter>(db,std::array{2});
    keys<HiddenCount>(db,std::array{1,2},{.p1=1});
    keys<NullTest>(db,std::array{1,3,4});
}
void transactions(char const* path) {
    ctdb::transactional_database<Schema,8192,8,8> db;
    CHECK(db.create(path)); CHECK(db.begin());
    for(auto row:seed) CHECK(db.insert<"events">(row));
    CHECK(db.commit());
    Insert::workspace<5> small;
    auto failed=Insert{}.execute(db,{},small,[](auto) { CHECK(false); });
    CHECK(!failed && failed.error().record==ctdb::error::workspace_exhausted);
    CHECK(db.get_table<"summary">().size()==0);
    Insert::workspace<8> work;
    unsigned seen{};
    CHECK(Insert{}.execute(db,{},work,[&](auto row) { CHECK((row.id==1 || row.id==2) && row.n==1); ++seen; }));
    CHECK(seen==2);
    CTE::workspace<8> cte;
    seen=0;
    CHECK(CTE{}.execute(db,{},cte,[&](auto row) { CHECK(row.bucket==static_cast<std::int64_t>(++seen) && row.n==1); }));
    CHECK(seen==2);
    CHECK(db.compact()); CHECK(db.close()); CHECK(db.open(path));
    CHECK(db.get_table<"summary">().size()==2);
    CHECK(db.get_table<"summary">().with_key(1,[](auto row) { CHECK(row.n==1); }));
    CHECK(db.close());
}
int main() {
    char directory[]="/dev/shm/ctdb-reporting-XXXXXX"; CHECK(::mkdtemp(directory));
    std::array<char,256> path{}; CHECK(ctdb::detail::disk::c_string(path, {directory, "/db.wal"}));
    { allocation_probe::scope scope; exercise(); transactions(path.data()); }
    auto const counts=allocation_probe::observed;
    CHECK(counts.cpp_allocations==0 && counts.c_allocations==0 && counts.deallocations==0);
    CHECK(::unlink(path.data())==0); CHECK(::rmdir(directory)==0);
    std::print("FILTER/HAVING/NULL ordering: zero measured allocations; {}\n", failures?"FAILED":"passed");
    return failures?1:0;
}
