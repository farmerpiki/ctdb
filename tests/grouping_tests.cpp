#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"

using Events = ctdb::sql::create_table<"CREATE TABLE events (id BIGINT PRIMARY KEY, bucket BIGINT NOT NULL, label TEXT NOT NULL, enabled BOOLEAN NOT NULL, amount INTEGER NOT NULL)", 16>;
using Summary = ctdb::sql::create_table<"CREATE TABLE summary (id BIGINT PRIMARY KEY, n BIGINT NOT NULL)">;
using Schema = ctdb::sql::catalog<Events, Summary>;
using Group = ctdb::sql::query<"SELECT bucket, COUNT(*) AS n, SUM(amount) AS total, MIN(amount) AS lo, MAX(amount) AS hi, BOOL_AND(enabled) AS all_on, BOOL_OR(enabled) AS any_on, EVERY(enabled) AS every_on, BIT_AND(amount) AS bits_and, BIT_OR(amount) AS bits_or, BIT_XOR(amount) AS bits_xor FROM events GROUP BY bucket ORDER BY bucket", Schema>;
using Average = ctdb::sql::query<"SELECT bucket, AVG(amount) AS mean FROM events GROUP BY bucket HAVING AVG(amount) > 2.5 ORDER BY bucket", Schema>;
using AverageDistinct = ctdb::sql::query<"SELECT AVG(DISTINCT amount) AS mean FROM events", Schema>;
using AverageEmpty = ctdb::sql::query<"SELECT AVG(amount) AS mean FROM events WHERE FALSE", Schema>;
using AverageZero = ctdb::sql::query<"SELECT AVG(amount) AS mean FROM events WHERE amount = 0", Schema>;
using Floats = ctdb::sql::create_table<"CREATE TABLE floats(id INTEGER PRIMARY KEY, bucket INTEGER NOT NULL, x FLOAT8)">;
using FloatSchema = ctdb::sql::catalog<Floats>;
using FloatGroup = ctdb::sql::query<"SELECT bucket, SUM(x) AS total, AVG(x) AS mean, MIN(x) AS lo, MAX(x) AS hi FROM floats GROUP BY bucket ORDER BY bucket", FloatSchema>;
using FloatDistinct = ctdb::sql::query<"SELECT AVG(DISTINCT x) AS mean, SUM(DISTINCT x) AS total FROM floats", FloatSchema>;
using FloatHaving = ctdb::sql::query<"SELECT bucket FROM floats GROUP BY bucket HAVING AVG(x)>2 ORDER BY bucket", FloatSchema>;
using FloatNull = ctdb::sql::query<"SELECT SUM(x) AS total, AVG(x) AS mean FROM floats WHERE id=4", FloatSchema>;
using FloatSum = ctdb::sql::query<"SELECT SUM(x) AS total FROM floats", FloatSchema>;
using FloatAverage = ctdb::sql::query<"SELECT AVG(x) AS mean FROM floats", FloatSchema>;
using FloatStats = ctdb::sql::query<"SELECT bucket, VAR_POP(x) AS vp, VAR_SAMP(x) AS vs, STDDEV_POP(x) AS sp, STDDEV_SAMP(x) AS ss FROM floats GROUP BY bucket ORDER BY bucket", FloatSchema>;
using FloatStatsDistinct = ctdb::sql::query<"SELECT VAR_POP(DISTINCT x) AS vp FROM floats", FloatSchema>;
using FloatStatsHaving = ctdb::sql::query<"SELECT bucket FROM floats GROUP BY bucket HAVING VAR_POP(x)>0 ORDER BY bucket", FloatSchema>;
using FloatStatsEmpty = ctdb::sql::query<"SELECT VAR_POP(x) AS vp, VAR_SAMP(x) AS vs FROM floats WHERE id=4", FloatSchema>;
static_assert(ctdb::decimal_value::from_average(*ctdb::numeric_integer::parse("9999999999999999999"),
    100000000000000000ULL)==ctdb::decimal_value(std::int64_t{100}));
using Multi = ctdb::sql::query<"SELECT bucket, enabled, COUNT(*) AS n FROM events GROUP BY bucket, enabled ORDER BY bucket, enabled", Schema>;
using Text = ctdb::sql::query<"SELECT label, COUNT(*) AS n FROM events GROUP BY label", Schema>;
using Alias = ctdb::sql::query<"SELECT bucket AS k, COUNT(*) AS n FROM events GROUP BY k ORDER BY k", Schema>;
using Ordinal = ctdb::sql::query<"SELECT bucket AS k, COUNT(*) AS n FROM events GROUP BY 1 ORDER BY 1", Schema>;
using Repeated = ctdb::sql::query<"SELECT bucket, COUNT(*) AS n FROM events GROUP BY bucket, bucket", Schema>;
using OnlyKeys = ctdb::sql::query<"SELECT bucket FROM events GROUP BY bucket", Schema>;
using Empty = ctdb::sql::query<"SELECT bucket, COUNT(*) AS n FROM events WHERE FALSE GROUP BY bucket", Schema>;
using Filtered = ctdb::sql::query<"SELECT bucket, COUNT(*) AS n FROM events WHERE enabled GROUP BY bucket", Schema>;
using Joined = ctdb::sql::query<"SELECT a.bucket, COUNT(*) AS n FROM events a JOIN events b ON a.bucket=b.bucket GROUP BY a.bucket", Schema>;
using Page = ctdb::sql::query<"SELECT bucket, COUNT(*) AS n FROM events GROUP BY bucket ORDER BY n DESC, bucket LIMIT $1 OFFSET $2", Schema>;
using LiteralPage = ctdb::sql::query<"SELECT bucket, COUNT(*) AS n FROM events GROUP BY bucket ORDER BY n DESC, bucket LIMIT 1", Schema>;
using Distinct = ctdb::sql::query<"SELECT DISTINCT bucket FROM events ORDER BY bucket", Schema>;
using DistinctText = ctdb::sql::query<"SELECT DISTINCT label FROM events", Schema>;
using DistinctMulti = ctdb::sql::query<"SELECT DISTINCT bucket, enabled FROM events ORDER BY bucket, enabled", Schema>;
using DistinctEmpty = ctdb::sql::query<"SELECT DISTINCT bucket FROM events WHERE FALSE", Schema>;
using DistinctStar = ctdb::sql::query<"SELECT DISTINCT * FROM events ORDER BY id", Schema>;
using DistinctAggregate = ctdb::sql::query<"SELECT DISTINCT COUNT(*) AS n FROM events", Schema>;
using DistinctGroup = ctdb::sql::query<"SELECT DISTINCT bucket, COUNT(*) AS n FROM events GROUP BY bucket", Schema>;
using All = ctdb::sql::query<"SELECT ALL bucket FROM events", Schema>;
using DuplicateColumn = ctdb::sql::query<"SELECT bucket AS a, bucket AS b, COUNT(*) AS n FROM events GROUP BY bucket", Schema>;
using InputPrecedence = ctdb::sql::query<"SELECT bucket AS enabled, enabled AS original, COUNT(*) AS n FROM events GROUP BY enabled, bucket", Schema>;
using Insert = ctdb::sql::statement<"INSERT INTO summary (id,n) SELECT bucket,COUNT(*) AS n FROM events GROUP BY bucket RETURNING id,n", Schema>;
using ReadCTE = ctdb::sql::statement<"WITH counts AS (SELECT bucket,COUNT(*) AS n FROM events GROUP BY bucket) SELECT bucket,n FROM counts ORDER BY bucket", Schema>;
using InsertDistinct = ctdb::sql::statement<"INSERT INTO summary (id,n) SELECT DISTINCT bucket, bucket AS n FROM events RETURNING id,n", Schema>;
static_assert(Group::needs_workspace && Group::requires_checked_execution);
static_assert(Group::output_capacity(64) == 64 && LiteralPage::output_capacity(64) == 1);
static_assert(LiteralPage::scratch_capacity(64) == 64);
static_assert(!DistinctAggregate::needs_workspace);
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "grouping line {}: {}\n", __LINE__,#__VA_ARGS__); } } while (false)
constexpr std::array<Events::row_type,5> seed{{
    {1,2,"x",true,3}, {2,1,"x",false,-2}, {3,2,"x",false,4},
    {4,1,"y",true,8}, {5,2,"x",true,0}
}};
struct fixture {
    ctdb::table<Events::row_type,64> events;
    ctdb::table<Summary::row_type,64> summary;
    fixture() { for (auto row : seed) CHECK(events.insert(row)); }
    auto view() const { return ctdb::sql::bind<Schema>(events,summary); }
};

void exercise() {
    fixture f;
    auto db=f.view();
    std::array<Group::workspace_type,64> scratch;
    unsigned count{};
    CHECK(Group{}.execute(db,[&](auto const& row) {
        CHECK(row.bucket == static_cast<std::int64_t>(count+1));
        CHECK(row.n == (row.bucket==1 ? 2 : 3));
        CHECK(row.total == (row.bucket==1 ? 6 : 7));
        CHECK(row.lo == (row.bucket==1 ? -2 : 0) && row.hi == (row.bucket==1 ? 8 : 4));
        CHECK(row.all_on == false && row.any_on == true && row.every_on == false);
        CHECK(row.bits_and == (row.bucket==1 ? 8 : 0));
        CHECK(row.bits_or == (row.bucket==1 ? -2 : 7) && row.bits_xor == (row.bucket==1 ? -10 : 7));
        auto blocked=f.events.erase(1);
        CHECK(!blocked && blocked.error()==ctdb::error::readers_active);
        ++count;
    },scratch));
    CHECK(count==2);
    std::array<Average::workspace_type,5> average_work;
    count=0;
    CHECK(Average{}.execute(db,[&](auto const& row) {
        CHECK(row.bucket==1 && row.mean==ctdb::decimal_value(std::int64_t{3}));
        ++count;
    },average_work));
    CHECK(count==1);
    std::array<AverageDistinct::workspace_type,5> distinct_average_work;
    CHECK(AverageDistinct{}.execute(db,[](auto const& row) {
        CHECK(row.mean==ctdb::decimal_value::from_scaled(std::int64_t{26},1));
    },distinct_average_work));
    CHECK(AverageEmpty{}.execute(db,[](auto const& row) {CHECK(!row.mean); }));
    CHECK(AverageZero{}.execute(db,[](auto const& row) {CHECK(row.mean==ctdb::decimal_value(std::int64_t{0})); }));
    auto failed=Group{}.execute(db,[](auto const&) { CHECK(false); },std::span(scratch).first(4));
    CHECK(!failed && failed.error()==ctdb::error::workspace_exhausted);
    std::array<LiteralPage::workspace_type,1> tiny_page;
    auto limited=LiteralPage{}.execute(db,[](auto const&) { CHECK(false); },tiny_page);
    CHECK(!limited && limited.error()==ctdb::error::workspace_exhausted);
    std::array<Distinct::workspace_type,2> tiny_distinct;
    auto dedup=Distinct{}.execute(db,[](auto const&) { CHECK(false); },tiny_distinct);
    CHECK(!dedup && dedup.error()==ctdb::error::workspace_exhausted);
    CHECK(Empty{}.execute(db,[](auto const&) { CHECK(false); }));
    CHECK(DistinctEmpty{}.execute(db,[](auto const&) { CHECK(false); }));
    CHECK(Page{}.execute(db,{.p1=0,.p2=0},[](auto const&) { CHECK(false); }));
    auto invalid=Page{}.execute(db,{.p1=-1,.p2=0},[](auto const&) { CHECK(false); });
    CHECK(!invalid && invalid.error()==ctdb::error::invalid_pagination);
    std::array<Page::workspace_type,5> page;
    count=0;
    CHECK(Page{}.execute(db,{.p1=1,.p2=1},[&](auto row) { CHECK(row.bucket==1 && row.n==2); ++count; },page));
    CHECK(count==1);
    CHECK(Page{}.execute(db,{.p1=2,.p2=9},[](auto const&) { CHECK(false); },page));
    std::array<DistinctText::workspace_type,5> text;
    count=0;
    CHECK(DistinctText{}.execute(db,[&](auto row) {
        CHECK(row.label=="x" || row.label=="y");
        bool borrowed=false;
        f.events.for_each([&](auto original) { borrowed |= row.label.data()==original.label.data(); });
        CHECK(borrowed); ++count;
    },text));
    CHECK(count==2);
    // Repeated runs and slot updates exercise fresh scratch state and grouping cardinality.
    for (unsigned step=0;step<32;++step) {
        CHECK(f.events.replace(1,{1,static_cast<std::int64_t>(step%7),"changed",step%2==0,static_cast<std::int32_t>(step)}));
        std::array<std::int64_t,7> counts{}, sums{};
        f.events.for_each([&](auto row) { ++counts[row.bucket]; sums[row.bucket]+=row.amount; });
        unsigned seen{};
        CHECK(Group{}.execute(db,[&](auto row) {
            CHECK(row.n==counts[row.bucket] && row.total==sums[row.bucket]); ++seen;
        },scratch));
        CHECK(seen==std::ranges::count_if(counts,[](auto n) { return n!=0; }));
    }
}
void float_exercise() {
    ctdb::table<Floats::row_type,8> floats;
    CHECK(floats.insert({1,1,ctdb::floating_value(1.0)}));
    CHECK(floats.insert({2,1,ctdb::floating_value(2.5)}));
    CHECK(floats.insert({3,2,ctdb::floating_value(3.0)}));
    CHECK(floats.insert({4,2,{}}));
    CHECK(floats.insert({5,1,ctdb::floating_value(2.5)}));
    auto db=ctdb::sql::bind<FloatSchema>(floats);
    std::array<FloatGroup::workspace_type,8> grouped;
    unsigned seen{};
    CHECK(FloatGroup{}.execute(db,[&](auto const& row) {
        if(row.bucket==1)CHECK(row.total->value==6.0 && row.mean->value==2.0 && row.lo->value==1.0 && row.hi->value==2.5);
        else CHECK(row.bucket==2 && row.total->value==3.0 && row.mean->value==3.0 && row.lo->value==3.0 && row.hi->value==3.0);
        ++seen;
    },grouped));
    CHECK(seen==2);
    std::array<FloatDistinct::workspace_type,8> distinct;
    CHECK(FloatDistinct{}.execute(db,[](auto const& row) {
        CHECK(row.total->value==6.5 && row.mean->value==6.5/3);
    },distinct));
    std::array<FloatHaving::workspace_type,8> having;
    seen=0;
    CHECK(FloatHaving{}.execute(db,[&](auto const& row) {CHECK(row.bucket==2);++seen;},having));
    CHECK(seen==1);
    CHECK(FloatNull{}.execute(db,[](auto const& row) {CHECK(!row.total && !row.mean); }));
    ctdb::table<Floats::row_type,8> overflow;
    auto const maximum=ctdb::floating_value(std::numeric_limits<double>::max());
    CHECK(overflow.insert({1,1,maximum}));CHECK(overflow.insert({2,1,maximum}));
    auto big=ctdb::sql::bind<FloatSchema>(overflow);
    auto sum_failure=FloatSum{}.execute(big,[](auto const&) {CHECK(false);});
    auto avg_failure=FloatAverage{}.execute(big,[](auto const&) {CHECK(false);});
    CHECK(!sum_failure && sum_failure.error()==ctdb::error::numeric_overflow);
    CHECK(!avg_failure && avg_failure.error()==ctdb::error::numeric_overflow);
    std::array<FloatStats::workspace_type,8> statistics;
    seen=0;
    CHECK(FloatStats{}.execute(db,[&](auto const& row) {
        if(row.bucket==1) {
            CHECK(row.vp->value==0.5 && row.vs->value==0.75);
            CHECK(row.sp->value==std::sqrt(0.5) && row.ss->value==std::sqrt(0.75));
        } else {
            CHECK(row.bucket==2 && row.vp->value==0.0 && !row.vs);
            CHECK(row.sp->value==0.0 && !row.ss);
        }
        ++seen;
    },statistics));
    CHECK(seen==2);
    std::array<FloatStatsDistinct::workspace_type,8> distinct_statistics;
    CHECK(FloatStatsDistinct{}.execute(db,[](auto const& row) {CHECK(row.vp && row.vp->value>0);},distinct_statistics));
    std::array<FloatStatsHaving::workspace_type,8> stats_having;
    seen=0;
    CHECK(FloatStatsHaving{}.execute(db,[&](auto const& row) {CHECK(row.bucket==1);++seen;},stats_having));
    CHECK(seen==1);
    CHECK(FloatStatsEmpty{}.execute(db,[](auto const& row) {CHECK(!row.vp && !row.vs);}));
}

void transactions(char const* path) {
    ctdb::transactional_database<Schema,8192,64,64> db;
    CHECK(db.create(path)); CHECK(db.begin());
    for (auto row:seed) CHECK(db.insert<"events">(row));
    CHECK(db.commit());
    Insert::workspace<4> too_small;
    auto failed=Insert{}.execute(db,{},too_small,[](auto) { CHECK(false); });
    CHECK(!failed && failed.error().record==ctdb::error::workspace_exhausted);
    CHECK(db.get_table<"summary">().size()==0);
    Insert::workspace<64> work;
    unsigned count{};
    CHECK(Insert{}.execute(db,{},work,[&](auto row) { CHECK(row.n==(row.id==1?2:3)); ++count; }));
    CHECK(count==2);
    ReadCTE::workspace<64> cte;
    count=0;
    CHECK(ReadCTE{}.execute(db,{},cte,[&](auto row) { CHECK(row.bucket==static_cast<std::int64_t>(++count)); }));
    CHECK(count==2);
    CHECK(db.close()); CHECK(db.open(path));
    CHECK(db.get_table<"summary">().size()==2);
    CHECK(db.get_table<"summary">().with_key(2,[](auto row) { CHECK(row.n==3); }));
    CHECK(db.begin()); CHECK(db.erase<"summary">(1)); CHECK(db.erase<"summary">(2)); CHECK(db.commit());
    InsertDistinct::workspace<64> distinct;
    CHECK(InsertDistinct{}.execute(db,{},distinct,[](auto row) { CHECK(row.id==row.n); }));
    CHECK(db.compact()); CHECK(db.close()); CHECK(db.open(path));
    CHECK(db.get_table<"summary">().size()==2);
    CHECK(db.close());
}
void print(auto const& row) {
    bool first=true;
    using Row=std::remove_cvref_t<decltype(row)>;
    template for (constexpr auto member:std::define_static_array(ctdb::detail::members<Row>())) {
        if (!first) std::putchar('|');
        first=false;
        auto const value=row.[:member:];
        auto scalar=[](auto v) {
            if constexpr (std::same_as<decltype(v),bool>) std::putchar(v?'t':'f');
            else if constexpr (std::same_as<decltype(v),std::string_view>) std::print("{}", v);
            else std::print("{}", static_cast<long long>(v));
        };
        if constexpr (requires { value.has_value(); }) { if (value) scalar(*value); }
        else scalar(value);
    }
    std::putchar('\n');
}
template<class Query>
void differential(bool script, fixture const& f, char const* label, typename Query::parameters params={}, char const* args="") {
    if (script) std::print("\\echo CASE {}\nPREPARE q AS {};\nEXECUTE q{};\nDEALLOCATE q;\n", label,Query::sql_text,args);
    else {
        std::print("CASE {}\n", label);
        std::array<typename Query::workspace_type,64> scratch;
        CHECK(Query{}.execute(f.view(),params,[](auto const& row) { print(row); },scratch));
    }
}
void postgres(bool script) {
    fixture f;
    if (script) {
        std::print("{};\n{};\n", Events::sql_text,Summary::sql_text);
        std::print("INSERT INTO events VALUES (1,2,'x',true,3),(2,1,'x',false,-2),(3,2,'x',false,4),(4,1,'y',true,8),(5,2,'x',true,0);\n");
    }
    differential<Group>(script,f,"ordered_group");
    differential<Multi>(script,f,"ordered_multi");
    differential<Text>(script,f,"text");
    differential<Alias>(script,f,"ordered_alias");
    differential<Ordinal>(script,f,"ordered_ordinal");
    differential<Repeated>(script,f,"repeated");
    differential<OnlyKeys>(script,f,"keys");
    differential<Empty>(script,f,"empty");
    differential<Filtered>(script,f,"filtered");
    differential<Joined>(script,f,"joined");
    differential<Page>(script,f,"ordered_page",{.p1=1,.p2=1},"(1,1)");
    differential<LiteralPage>(script,f,"ordered_literal_page");
    differential<Distinct>(script,f,"ordered_distinct");
    differential<DistinctText>(script,f,"distinct_text");
    differential<DistinctMulti>(script,f,"ordered_distinct_multi");
    differential<DistinctEmpty>(script,f,"distinct_empty");
    differential<DistinctStar>(script,f,"ordered_distinct_star");
    differential<DistinctAggregate>(script,f,"distinct_aggregate");
    differential<DistinctGroup>(script,f,"distinct_group");
    differential<All>(script,f,"all");
    differential<DuplicateColumn>(script,f,"duplicate_column");
    differential<InputPrecedence>(script,f,"input_precedence");
}
int main(int argc,char** argv) {
    if (argc==2) { postgres(std::string_view(argv[1])=="--postgres-script"); return failures?1:0; }
    char directory[]="/dev/shm/ctdb-grouping-XXXXXX"; CHECK(::mkdtemp(directory));
    std::array<char,256> path{}; CHECK(ctdb::detail::disk::c_string(path, {directory, "/db.wal"}));
    { allocation_probe::scope scope; exercise(); float_exercise(); transactions(path.data()); }
    auto const counts=allocation_probe::observed;
    CHECK(counts.cpp_allocations==0 && counts.c_allocations==0 && counts.deallocations==0);
    CHECK(::unlink(path.data())==0); CHECK(::rmdir(directory)==0);
    std::print("Grouped/DISTINCT queries and WAL mutations: zero measured allocations; {}\n", failures?"FAILED":"passed");
    return failures?1:0;
}
