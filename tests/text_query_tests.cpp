#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdio>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"

using Items=ctdb::sql::create_table<"CREATE TABLE items (id BIGINT PRIMARY KEY, name TEXT NOT NULL, bucket INTEGER NOT NULL, hits INTEGER NOT NULL)",32>;
using Schema=ctdb::sql::catalog<Items>;
template<ctdb::sql::fixed_string SQL> using Query=ctdb::sql::query<SQL,Schema>;
using Like=Query<"SELECT id,name FROM items WHERE name LIKE $1 ORDER BY id">;
using Stream=Query<"SELECT id,name FROM items WHERE name LIKE $1">;
using Point=Query<"SELECT id,name FROM items WHERE id=1 AND name LIKE $1">;
using Zero=Query<"SELECT id,name FROM items WHERE name LIKE $1 LIMIT 0">;
using ILike=Query<"SELECT id,name FROM items WHERE name ILIKE $1 ORDER BY id">;
using Negated=Query<"SELECT id,name FROM items WHERE name NOT LIKE 'A%' ORDER BY id">;
using NegatedI=Query<"SELECT id,name FROM items WHERE NOT (name ILIKE 'a%') ORDER BY id">;
using Escaped=Query<"SELECT id,name FROM items WHERE name LIKE 'a!_%' ESCAPE '!' ORDER BY id">;
using UnicodeEscape=Query<"SELECT id,name FROM items WHERE name LIKE 'a§%%' ESCAPE '§' ORDER BY id">;
using NoEscape=Query<"SELECT id,name FROM items WHERE name LIKE $1 ESCAPE '' ORDER BY id">;
using PatternPercentEscape=Query<"SELECT id,name FROM items WHERE name LIKE 'a%%b' ESCAPE '%' ORDER BY id">;
using Ordered=Query<R"(SELECT id,name FROM items ORDER BY name COLLATE "C",id)">;
using Page=Query<R"(SELECT id,name FROM items ORDER BY name COLLATE "POSIX" DESC NULLS LAST,id LIMIT $1 OFFSET $2)">;
using Compare=Query<R"(SELECT id,name FROM items WHERE name COLLATE "C" > 'a' ORDER BY id)">;
using Between=Query<R"(SELECT id,name FROM items WHERE name COLLATE "C" BETWEEN 'A' AND 'b' ORDER BY id)">;
using Group=Query<R"(SELECT name,COUNT(*) AS n FROM items GROUP BY name HAVING name LIKE 'a%' ORDER BY name COLLATE "C")">;
using Filter=Query<"SELECT bucket,COUNT(*) FILTER(WHERE name ILIKE $1) AS n FROM items GROUP BY bucket HAVING COUNT(*) FILTER(WHERE name ILIKE $1)>0 ORDER BY bucket">;
using Join=Query<"SELECT a.id,a.name FROM items a JOIN items b ON a.id=b.id WHERE b.name LIKE $1 ORDER BY a.id">;
using Update=ctdb::sql::statement<"UPDATE items SET hits=hits+1 WHERE name ILIKE $1 RETURNING id,name",Schema>;
using Delete=ctdb::sql::statement<"DELETE FROM items WHERE name LIKE 'a!_%' ESCAPE '!' RETURNING id,name",Schema>;
static_assert(std::same_as<decltype(Like::parameters::p1),std::optional<std::string_view>>);
static_assert(Like::requires_checked_execution);
static_assert(ctdb::detail::valid_utf8("é😀"));
static_assert(ctdb::detail::like_match<false>("é","_"));
static_assert(!ctdb::detail::like_match<false>("é","__"));
static_assert(ctdb::detail::like_match<false>("😀","_"));
static_assert(!ctdb::detail::like_match<true>("É","é"));
static_assert(ctdb::detail::like_match<true>("ÁBC","Ábc"));
unsigned failures{};
#define CHECK(...) do { if (!(__VA_ARGS__)) { ++failures; std::print(stderr, "text line {}: {}\n", __LINE__,#__VA_ARGS__); } } while(false)
constexpr std::array<Items::row_type,9> seed{{
    {1,"Alpha",0,0},{2,"alphabet",0,0},{3,"a_b",1,0},{4,"a%b",1,0},{5,"",2,0},
    {6,"é",2,0},{7,"😀",3,0},{8,"A",3,0},{9,"beta",4,0}
}};
struct fixture {
    ctdb::table<Items::row_type,16> items;
    fixture(){for(auto row:seed) CHECK(items.insert(row));}
    auto view() const {return ctdb::sql::bind<Schema>(items);}
};
template<class Q,std::size_t N> void ids(fixture const& f,std::array<int,N> expected,typename Q::parameters params={}) {
    std::array<typename Q::workspace_type,16> scratch;
    std::size_t seen{};
    CHECK(Q{}.execute(f.view(),params,[&](auto const& row) {
        if constexpr (N==0) CHECK(false);
        else { CHECK(seen<N); if(seen<N) CHECK(row.id==expected[seen]); }
        CHECK(f.items.with_key(row.id,[&](auto original){CHECK(original.name.data()==row.name.data());}));
        ++seen;
    },scratch));
    CHECK(seen==N);
}
// Independent dynamic-programming oracle for short ASCII patterns.
bool reference(std::string_view text,std::string_view pattern,bool insensitive) {
    std::array<std::array<bool,6>,6> dp{}; dp[0][0]=true;
    std::size_t tokens{};
    for(std::size_t i=0;i<pattern.size();++i) {
        char token=pattern[i]; bool escaped=token==92;
        if(escaped) token=pattern[++i];
        ++tokens;
        for(std::size_t j=0;j<=text.size();++j) {
            if(!escaped && token=='%') dp[tokens][j]=dp[tokens-1][j] || (j && dp[tokens][j-1]);
            else if(j) {
                auto fold=[&](char c){return insensitive && c>='A' && c<='Z'?char(c+32):c;};
                dp[tokens][j]=dp[tokens-1][j-1] && ((!escaped && token=='_') || fold(token)==fold(text[j-1]));
            }
        }
    }
    return dp[tokens][text.size()];
}
consteval auto pattern_corpus() {
    struct entry {
        std::array<char,4> bytes{};
        std::size_t size{},count{};
        std::array<ctdb::detail::like_token,4> exact{},folded{};
    };
    std::vector<entry> result;
    constexpr std::array alphabet{'a','b','%','_',char(92)};
    std::size_t combinations=1;
    for(std::size_t size=0;size<=4;++size,combinations*=alphabet.size()) {
        for(std::size_t code=0;code<combinations;++code) {
            entry e{.size=size};auto n=code;
            for(std::size_t i=0;i<size;++i){e.bytes[i]=alphabet[n%alphabet.size()];n/=alphabet.size();}
            std::string_view pattern(e.bytes.data(),size);
            if(!ctdb::detail::validate_pattern(pattern,{})) continue;
            auto const exact=ctdb::detail::compile_like_pattern<false>(pattern);
            auto const folded=ctdb::detail::compile_like_pattern<true>(pattern);
            e.count=exact.size();
            std::ranges::copy(exact,e.exact.begin());std::ranges::copy(folded,e.folded.begin());
            result.push_back(e);
        }
    }
    return result;
}
constexpr auto compiled_patterns=std::define_static_array(pattern_corpus());
static_assert(compiled_patterns.size()==651);
constexpr auto folded_pattern=std::define_static_array(ctdb::detail::compile_like_pattern<true>("A§_É%",{true,U'§'}));
static_assert(ctdb::detail::match_like<true>("a_Étail",ctdb::detail::compiled_like_pattern{folded_pattern}));
static_assert(!ctdb::detail::match_like<true>("a_étail",ctdb::detail::compiled_like_pattern{folded_pattern}));
void matcher() {
    constexpr std::array letters{'a','A','b'};
    std::array<char,4> text{};
    for(auto const& entry:compiled_patterns) {
        std::string_view const p(entry.bytes.data(),entry.size);
        auto const exact=ctdb::detail::compiled_like_pattern{std::span(entry.exact).first(entry.count)};
        auto const folded=ctdb::detail::compiled_like_pattern{std::span(entry.folded).first(entry.count)};
        std::size_t text_count=1;
        for(std::size_t tn=0;tn<=4;++tn,text_count*=letters.size()) {
            for(std::size_t tcode=0;tcode<text_count;++tcode) {
                auto n=tcode;
                for(std::size_t i=0;i<tn;++i){text[i]=letters[n%letters.size()];n/=letters.size();}
                std::string_view const value(text.data(),tn);
                auto const sensitive=reference(value,p,false),insensitive=reference(value,p,true);
                CHECK(ctdb::detail::like_match<false>(value,p)==sensitive);
                CHECK(ctdb::detail::like_match<true>(value,p)==insensitive);
                CHECK(ctdb::detail::match_like<false>(value,exact)==sensitive);
                CHECK(ctdb::detail::match_like<true>(value,folded)==insensitive);
            }
        }
    }
    constexpr std::array<std::string_view,7> invalid{
        std::string_view("\0",1),"\xc0\xaf","\xed\xa0\x80","\xf4\x90\x80\x80","\x80","\xe2\x82","\xf5\x80\x80\x80"};
    for(auto value:invalid) {
        CHECK(!ctdb::detail::valid_utf8(value));
        CHECK(ctdb::detail::validate_pattern(value,{}).error()==ctdb::error::invalid_text_encoding);
        std::array<char,8> escaped{};escaped[0]=92;
        std::ranges::copy(value,escaped.begin()+1);
        CHECK(ctdb::detail::validate_pattern({escaped.data(),value.size()+1},{}).error()==ctdb::error::invalid_text_encoding);
    }
    CHECK(ctdb::detail::validate_pattern("abc\\",{}).error()==ctdb::error::invalid_pattern);
    CHECK(ctdb::detail::valid_utf8(""));
    CHECK(ctdb::detail::valid_utf8("\xf4\x8f\xbf\xbf"));
    CHECK(ctdb::detail::like_match<false>("é😀","__"));
}
void exercise() {
    fixture f;
    ids<Like>(f,std::array{2,3,4},{.p1="a%"});
    ids<ILike>(f,std::array{1,2,3,4,8},{.p1="a%"});
    ids<Like>(f,std::array{6,7,8},{.p1="_"});
    ids<Like>(f,std::array{5},{.p1=""});
    ids<Like>(f,std::array{1,2,3,4,5,6,7,8,9},{.p1="%"});
    ids<Like>(f,std::array<int,0>{},{.p1="a%z"});
    ids<Negated>(f,std::array{2,3,4,5,6,7,9});
    ids<NegatedI>(f,std::array{5,6,7,9});
    ids<Escaped>(f,std::array{3});
    ids<UnicodeEscape>(f,std::array{4});
    ids<PatternPercentEscape>(f,std::array{4});
    std::array<char,4> escaped{'a',92,'_','%'};
    ids<Like>(f,std::array{3},{.p1=std::string_view{escaped.data(),escaped.size()}});
    ids<NoEscape>(f,std::array<int,0>{},{.p1=std::string_view{escaped.data(),escaped.size()}});
    ids<Ordered>(f,std::array{5,8,1,4,3,2,9,6,7});
    ids<Page>(f,std::array{9,2,3},{.p1=3,.p2=2});
    ids<Compare>(f,std::array{2,3,4,6,7,9});
    ids<Between>(f,std::array{1,2,3,4,8});
    ids<Join>(f,std::array{2,3,4},{.p1="a%"});
    std::array<Group::workspace_type,16> grouped;
    std::array<std::string_view,3> names{"a%b","a_b","alphabet"};
    unsigned seen{};
    CHECK(Group{}.execute(f.view(),[&](auto row){CHECK(seen<3);if(seen<3)CHECK(row.name==names[seen]);CHECK(row.n==1);++seen;},grouped));
    CHECK(seen==3);
    std::array<Filter::workspace_type,16> filtered;
    seen=0;
    CHECK(Filter{}.execute(f.view(),{.p1="a%"},[&](auto row) {
        constexpr std::array buckets{0,1,3},counts{2,2,1};
        CHECK(seen<3);if(seen<3)CHECK(row.bucket==buckets[seen] && row.n==counts[seen]);++seen;
    },filtered));
    CHECK(seen==3);
    std::array<Like::workspace_type,16> work;
    std::array<char,2> bad_pattern{'a',92};
    auto result=Like{}.execute(f.view(),{.p1=std::string_view{bad_pattern.data(),2}},[](auto){CHECK(false);},work);
    CHECK(!result && result.error()==ctdb::error::invalid_pattern);
    std::array<char,1> malformed{char(0xff)};
    result=Like{}.execute(f.view(),{.p1=std::string_view{malformed.data(),1}},[](auto){CHECK(false);},work);
    CHECK(!result && result.error()==ctdb::error::invalid_text_encoding);
    result=Like{}.execute(f.view(),{.p1="%"},[](auto){CHECK(false);},std::span(work).first(1));
    CHECK(!result && result.error()==ctdb::error::workspace_exhausted);
    CHECK(f.items.insert({10,{malformed.data(),1},0,0}));
    result=Like{}.execute(f.view(),{.p1="%"},[](auto){CHECK(false);},work);
    CHECK(!result && result.error()==ctdb::error::invalid_text_encoding);
    result=Stream{}.execute(f.view(),{.p1="%"},[](auto){CHECK(false);});
    CHECK(!result && result.error()==ctdb::error::invalid_text_encoding);
    seen=0;
    result=Point{}.execute(f.view(),{.p1="%"},[&](auto row){CHECK(row.id==1);++seen;});
    CHECK(result && seen==1); // The same primary-key candidate selection applies to validation.
    CHECK(f.items.replace(1,{1,{malformed.data(),1},0,0}));
    result=Point{}.execute(f.view(),{.p1="%"},[](auto){CHECK(false);});
    CHECK(!result && result.error()==ctdb::error::invalid_text_encoding);
    CHECK(Zero{}.execute(f.view(),{.p1=std::string_view{bad_pattern.data(),2}},[](auto){CHECK(false);}));
}
using Validation=ctdb::sql::create_table<"CREATE TABLE validation(id INTEGER PRIMARY KEY,a TEXT NOT NULL,b TEXT)",16>;
using ValidationCatalog=ctdb::sql::catalog<Validation>;
struct counted_table {
    using row_type=Validation::row_type;
    using storage_type=ctdb::table<row_type,8>;
    using key_type=storage_type::key_type;
    storage_type rows;
    mutable unsigned scans{},probes{},visits{};
    void reset(){scans=probes=visits=0;}
    template<class F> bool for_each_while(F&& f) const {
        ++scans;return rows.for_each_while([&](auto const& row){++visits;return f(row);});
    }
    template<class F> bool with_key(key_type key,F&& f) const {
        ++probes;return rows.with_key(key,[&](auto const& row){++visits;f(row);});
    }
    template<class F> void read_scope(F&& f) const {rows.read_scope(std::forward<F>(f));}
};
void validation_scans() {
    counted_table table;
    CHECK(table.rows.insert({1,"Alpha","Beta"}));CHECK(table.rows.insert({2,"Alpha",{}}));
    auto const view=ctdb::sql::bind<ValidationCatalog>(table);
    using Multiple=ctdb::sql::query<"SELECT id FROM validation WHERE a LIKE 'A%' OR b LIKE 'B%' OR a LIKE '%a'",ValidationCatalog>;
    unsigned seen{};
    CHECK(Multiple{}.execute(view,[&](auto){++seen;}));
    CHECK(seen==2 && table.scans==2 && table.probes==0 && table.visits==4);
    using Point=ctdb::sql::query<"SELECT id FROM validation WHERE id=1 AND a LIKE 'A%' AND b LIKE 'B%'",ValidationCatalog>;
    table.reset();seen=0;
    CHECK(Point{}.execute(view,[&](auto row){CHECK(row.id==1);++seen;}));
    CHECK(seen==1 && table.scans==0 && table.probes==2 && table.visits==2);
    using Joined=ctdb::sql::query<"SELECT l.id FROM validation l JOIN validation r ON l.id=r.id WHERE l.a LIKE '%' AND l.b LIKE '%' AND r.a LIKE '%' AND r.b LIKE '%'",ValidationCatalog>;
    table.reset();seen=0;
    CHECK(Joined{}.execute(view,[&](auto row){CHECK(row.id==1);++seen;}));
    CHECK(seen==1 && table.scans==3 && table.probes==2 && table.visits==8);
    std::array<char,1> invalid{char(0xff)};
    CHECK(table.rows.insert({3,"Alpha",std::string_view(invalid.data(),1)}));
    table.reset();
    auto const failed=Multiple{}.execute(view,[](auto){CHECK(false);});
    CHECK(!failed && failed.error()==ctdb::error::invalid_text_encoding);
    CHECK(table.scans==1 && table.visits==3);
    // Invalid text outside a narrowed key candidate remains outside preflight.
    CHECK(Point{}.execute(view,[](auto row){CHECK(row.id==1);}));
}
void transactions(char const* path) {
    ctdb::transactional_database<Schema,8192,16> db;
    CHECK(db.create(path));CHECK(db.begin());for(auto row:seed)CHECK(db.insert<"items">(row));CHECK(db.commit());
    Update::workspace<16> update;
    unsigned seen{};
    CHECK(Update{}.execute(db,{.p1="a%"},update,[&](auto){++seen;}));CHECK(seen==5);
    CHECK(db.close());CHECK(db.open(path));
    CHECK(db.get_table<"items">().with_key(1,[](auto row){CHECK(row.hits==1);}));
    Delete::workspace<16> remove;
    seen=0;
    CHECK(Delete{}.execute(db,{},remove,[&](auto row){CHECK(row.id==3 && row.name=="a_b");++seen;}));
    CHECK(seen==1 && !db.get_table<"items">().contains(3));
    std::array<char,1> malformed{char(0xff)};
    auto failed=Update{}.execute(db,{.p1=std::string_view{malformed.data(),1}},update,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::invalid_text_encoding);
    CHECK(db.get_table<"items">().with_key(1,[](auto row){CHECK(row.hits==1);}));
    using Upsert=ctdb::sql::statement<"INSERT INTO items VALUES(1,'replacement',0,7) ON CONFLICT(id) DO UPDATE SET name=excluded.name,hits=excluded.hits WHERE items.name ILIKE $1 RETURNING *",Schema>;
    Upsert::workspace<1> upsert;
    CHECK(Upsert{}.execute(db,{"not-matched"},upsert,[](auto){CHECK(false);}));
    std::array<char,2> dangling{'a',92};
    failed=Upsert{}.execute(db,{std::string_view{dangling.data(),dangling.size()}},upsert,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::invalid_pattern);
    failed=Upsert{}.execute(db,{std::string_view{malformed.data(),malformed.size()}},upsert,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::invalid_text_encoding);
    CHECK(db.get_table<"items">().with_key(1,[](auto row){CHECK(row.name=="Alpha" && row.hits==1);}));
    seen=0;CHECK(Upsert{}.execute(db,{"a%"},upsert,[&](auto row){CHECK(row.name=="replacement" && row.hits==7);++seen;}));CHECK(seen==1);
    using InvalidCandidate=ctdb::sql::statement<"INSERT INTO items VALUES(1,$1,0,9) ON CONFLICT(id) DO UPDATE SET name=excluded.name WHERE excluded.name LIKE '%' RETURNING *",Schema>;
    InvalidCandidate::workspace<1> invalid;
    failed=InvalidCandidate{}.execute(db,{std::string_view{malformed.data(),malformed.size()}},invalid,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::invalid_text_encoding);
    // The first candidate is applied before the second conflicts and fails; the
    // transaction must roll it back and publish no RETURNING rows.
    using Partial=ctdb::sql::statement<"INSERT INTO items VALUES(12,'first',0,0),(1,$1,0,0) ON CONFLICT(id) DO UPDATE SET name=excluded.name WHERE excluded.name LIKE '%' RETURNING *",Schema>;
    Partial::workspace<2> partial;
    failed=Partial{}.execute(db,{std::string_view{malformed.data(),malformed.size()}},partial,[](auto){CHECK(false);});
    CHECK(!failed && failed.error().record==ctdb::error::invalid_text_encoding);
    CHECK(!db.get_table<"items">().contains(12));
    CHECK(db.get_table<"items">().with_key(1,[](auto row){CHECK(row.name=="replacement" && row.hits==7);}));
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));
    CHECK(!db.get_table<"items">().contains(3));CHECK(db.close());
}
int main() {
    char directory[]="/dev/shm/ctdb-text-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path{};CHECK(ctdb::detail::disk::c_string(path, {directory, "/db.wal"}));
    {allocation_probe::scope scope;matcher();exercise();validation_scans();transactions(path.data());}
    auto const counts=allocation_probe::observed;
    CHECK(counts.cpp_allocations==0 && counts.c_allocations==0 && counts.deallocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
    std::print("UTF8 patterns/C text ordering: zero measured allocations; {}\n", failures?"FAILED":"passed");
    return failures?1:0;
}
