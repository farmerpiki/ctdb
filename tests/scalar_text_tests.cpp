#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
#include "upstream/float_text_bits.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n BIGINT,v TEXT)",32>;
struct C:ctdb::sql::catalog<T> {static constexpr std::size_t computed_text_bytes=64;};
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
struct observed:ctdb::table<T::row_type,8> {
    using base=ctdb::table<T::row_type,8>;mutable unsigned scans{},probes{};
    template<class F>bool for_each_while(F&& f)const {++scans;return base::for_each_while(std::forward<F>(f));}
    template<class F>bool with_key(key_type key,F&& f)const {++probes;return base::with_key(key,std::forward<F>(f));}
};
static_assert(std::string_view(*ctdb::detail::scalar_text_value(std::int64_t(-123)))=="-123");
static_assert(std::string_view(*ctdb::detail::scalar_text_value(ctdb::decimal_value::from_scaled(std::int64_t{12500},4)))=="1.2500");
using Owned=Q<"SELECT 1.2500::TEXT AS v">;
static_assert(ctdb::detail::owned_text_type(^^decltype(Owned::result_type::v)));
using Nullable=Q<"SELECT concat_ws(NULL,1) AS v">;
static_assert(requires(Nullable::result_type r){r.v.has_value();});
using Nonnull=Q<"SELECT concat(NULL) AS v">;
static_assert(!ctdb::sql::detail::nullable_type(^^decltype(Nonnull::result_type::v)));
template<class Float,class Value,class UInt,ctdb::sql::fixed_string SQL,std::size_t N,class DB>
void roundtrip(DB const& db,std::array<UInt,N> const& patterns) {
    for(auto bits:patterns) {
        auto const input=std::bit_cast<Float>(bits);if(!std::isfinite(input))continue;
        unsigned rows{};require(Q<SQL>{}.execute(db,{.p1=Value(input)},[&](auto const& row){
            ++rows;require(std::bit_cast<UInt>(ctdb::sql::detail::unbox(row.v).value)==bits);
        }));require(rows==1);
    }
}
void durable_text() {
    char directory[]="/dev/shm/ctdb-scalar-text-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<C,4096,8> db;require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,7,"a"}));require(db.insert<"t">({2,11,"b"}));require(db.commit());
    using Update=ctdb::sql::statement<"UPDATE t SET v=concat_ws(':',v,n,true) WHERE id=1 RETURNING v",C>;
    Update::workspace<8> work;unsigned rows{};
    require(Update{}.execute(db,{},work,[&](auto const& row){++rows;require(row.v=="a:7:t");}));require(rows==1);
    auto const sequence=db.committed_sequence();
    using Reject=ctdb::sql::statement<"UPDATE t SET v=concat(v,repeat('x',id*20)) RETURNING v",C>;
    Reject::workspace<8> rejected;rows=0;
    auto const result=Reject{}.execute(db,{},rejected,[&](auto const&){++rows;});
    require(!result && result.error().record==ctdb::error::text_too_long && rows==0);
    require(db.committed_sequence()==sequence && !db.in_transaction());
    using With=ctdb::sql::statement<"WITH a AS (UPDATE t SET v=n::TEXT WHERE id=2 RETURNING id,v) SELECT concat(v,'!') AS v FROM a",C>;
    With::workspace<8> with;rows=0;
    require(With{}.execute(db,{},with,[&](auto const& row){++rows;require(row.v=="11!");}));require(rows==1);
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v=="a:7:t");}));
    require(db.get_table<"t">().with_key(2,[](auto const& row){require(row.v=="11");}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";require(argc==1 || script || oracle);
    observed table;require(table.insert({1,7,"a"}));require(table.insert({2,11,"b"}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,n BIGINT,v TEXT);INSERT INTO t VALUES(1,7,'a'),(2,11,'b');");
    allocation_probe::scope allocations;unsigned cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL>(std::optional<std::string_view> expected) {
        ++cases;if(script){std::println("\\echo CASE text_{}\n{};",cases,SQL.view());return;}
        if(oracle)std::println("CASE text_{}",cases);
        unsigned rows{};require(Q<SQL>{}.execute(db,[&](auto const& row){
            ++rows;
            if constexpr(requires{row.v.has_value();}) {require(row.v.has_value()==expected.has_value());if(!row.v){if(oracle)std::println("");return;}}
            auto const text=ctdb::detail::raw_text(ctdb::sql::detail::unbox(row.v));require(expected && text==*expected);
            if(oracle)std::println("{}",text);
        }));require(rows==1);
    };
    check.template operator()<"SELECT 1.2500::TEXT AS v">("1.2500");
    check.template operator()<"SELECT (-1.2500)::TEXT AS v">("-1.2500");
    check.template operator()<"SELECT 9223372036854775807::TEXT AS v">("9223372036854775807");
    check.template operator()<"SELECT (-9223372036854775808)::TEXT AS v">("-9223372036854775808");
    check.template operator()<"SELECT true::TEXT AS v">("true");
    check.template operator()<"SELECT false::TEXT AS v">("false");
    check.template operator()<"SELECT CAST(1.2500 AS VARCHAR(4)) AS v">("1.25");
    check.template operator()<"SELECT CAST(1.25 AS CHAR(8)) AS v">("1.25    ");
    check.template operator()<"SELECT DATE '2026-10-05'::TEXT AS v">("2026-10-05");
    check.template operator()<"SELECT TIME '12:34:56.123456'::TEXT AS v">("12:34:56.123456");
    check.template operator()<"SELECT TIME '24:00:00'::TEXT AS v">("24:00:00");
    check.template operator()<"SELECT TIMESTAMP '2026-10-05 12:34:56.123456'::TEXT AS v">("2026-10-05 12:34:56.123456");
    check.template operator()<"SELECT DATE '5874897-12-31'::TEXT AS v">("5874897-12-31");
    check.template operator()<"SELECT TIMESTAMP '294276-12-31 23:59:59.999999'::TEXT AS v">("294276-12-31 23:59:59.999999");
    check.template operator()<"SELECT 1.25::FLOAT8::TEXT AS v">("1.25");
    check.template operator()<"SELECT 1.25::REAL::TEXT AS v">("1.25");
    check.template operator()<"SELECT 'NaN'::FLOAT8::TEXT AS v">("NaN");
    check.template operator()<"SELECT 'Infinity'::FLOAT8::TEXT AS v">("Infinity");
    check.template operator()<"SELECT '-Infinity'::REAL::TEXT AS v">("-Infinity");
    check.template operator()<"SELECT '-0'::FLOAT8::TEXT AS v">("-0");
    check.template operator()<"SELECT 'x='||1.2500 AS v">("x=1.2500");
    check.template operator()<"SELECT 1.2500||'=x' AS v">("1.2500=x");
    check.template operator()<"SELECT 'x='||true AS v">("x=true");
    check.template operator()<"SELECT false||'=x' AS v">("false=x");
    check.template operator()<"SELECT 'x='||DATE '2026-10-05' AS v">("x=2026-10-05");
    check.template operator()<"SELECT TIME '12:34:56'||'=x' AS v">("12:34:56=x");
    check.template operator()<"SELECT 'x='||1.25::FLOAT8 AS v">("x=1.25");
    check.template operator()<"SELECT concat('one') AS v">("one");
    check.template operator()<"SELECT concat(NULL) AS v">("");
    check.template operator()<"SELECT concat(NULL,NULL) AS v">("");
    check.template operator()<"SELECT concat(1,2,3,'hello',true,false,DATE '2010-03-09') AS v">("123hellotf2010-03-09");
    check.template operator()<"SELECT concat_ws('#','one') AS v">("one");
    check.template operator()<"SELECT concat_ws(',',10,20,NULL,30) AS v">("10,20,30");
    check.template operator()<"SELECT concat_ws('',10,20,NULL,30) AS v">("102030");
    check.template operator()<"SELECT concat_ws(',',NULL,NULL) AS v">("");
    check.template operator()<"SELECT concat_ws('#',NULL,'',NULL,'a','') AS v">("#a#");
    check.template operator()<"SELECT concat('x','b'::CHAR(4)) AS v">("xb   ");
    check.template operator()<"SELECT 'x'||'b'::CHAR(4) AS v">("xb");
    check.template operator()<"SELECT concat_ws('é','界',true,1.20) AS v">("界été1.20");
    check.template operator()<"SELECT concat_ws('|'::CHAR(3),'a','b') AS v">("a|b");
    check.template operator()<"SELECT concat('x=',1.25::FLOAT8,',',TIME '24:00:00') AS v">("x=1.25,24:00:00");
    check.template operator()<"SELECT concat_ws(',',concat(NULL,true),concat('x',false)) AS v">("t,xf");
    check.template operator()<"SELECT concat('sum=',sum(n)) AS v FROM t">("sum=18");
    check.template operator()<"SELECT sum(n)::TEXT AS v FROM t">("18");
    check.template operator()<"SELECT 'sum='||sum(n) AS v FROM t">("sum=18");
    check.template operator()<"SELECT concat_ws(',',sum(n),max(v)) AS v FROM t">("18,b");
    check.template operator()<"SELECT coalesce(NULL::NUMERIC,1.2500)::TEXT AS v">("1.2500");
    check.template operator()<"SELECT v FROM (SELECT 1.2500::TEXT AS v) s">("1.2500");
    check.template operator()<"SELECT v FROM (SELECT concat_ws(',',1.25,true) AS v UNION ALL SELECT 'later') s LIMIT 1">("1.25,t");
    check.template operator()<"WITH a AS (SELECT 1.2500::TEXT AS v) SELECT concat(v,'!') AS v FROM a">("1.2500!");
    check.template operator()<"SELECT upper(concat(true,'!',false)) AS v">("T!F");
    check.template operator()<"SELECT concat_ws(NULL,10,20,NULL,30) AS v">(std::nullopt);
    check.template operator()<"SELECT NULL::NUMERIC::TEXT AS v">(std::nullopt);
    check.template operator()<"SELECT NULL::FLOAT8::TEXT AS v">(std::nullopt);
    check.template operator()<"SELECT 'x='||NULL::NUMERIC AS v">(std::nullopt);
    check.template operator()<"SELECT sum(n)::TEXT AS v FROM t WHERE id=9">(std::nullopt);
    check.template operator()<"SELECT concat(sum(n)) AS v FROM t WHERE id=9">("");
    require(cases==57);if(script || oracle)return 0;
    roundtrip<double,ctdb::floating_value,std::uint64_t,"SELECT $1::FLOAT8::TEXT::FLOAT8 AS v">(db,upstream_float8_bits);
    roundtrip<float,ctdb::real_value,std::uint32_t,"SELECT $1::REAL::TEXT::REAL AS v">(db,upstream_float4_bits);
    auto error=[&]<ctdb::sql::fixed_string SQL>(ctdb::error expected) {
        unsigned rows{};auto const result=Q<SQL>{}.execute(db,[&](auto const&){++rows;});require(!result && result.error()==expected && rows==0);
    };
    error.template operator()<"SELECT concat(v,repeat('x',id*40)) FROM t">(ctdb::error::text_too_long);
    error.template operator()<"SELECT concat_ws(NULL,1/0)">(ctdb::error::division_by_zero);
    using Params=Q<"SELECT concat_ws($1,$2::NUMERIC,$3::BOOLEAN,$4::TEXT) AS v">;
    unsigned rows{};require(Params{}.execute(db,{.p1="/",.p2=*ctdb::decimal_value::parse("1.2500"),.p3=true,.p4="界"},[&](auto const& row){++rows;require(row.v=="1.2500/t/界");}));require(rows==1);
    using Repeated=Q<"SELECT concat($1,$1::NUMERIC) AS v">;
    rows=0;require(Repeated{}.execute(db,{.p1=*ctdb::decimal_value::parse("1.2500")},[&](auto const& row){++rows;require(row.v=="1.25001.2500");}));require(rows==1);
    using Cached=Q<"WITH a AS (SELECT concat_ws(',',n,true) AS v,id FROM t WHERE id=1) SELECT l.v AS v FROM a l JOIN a r ON l.id=r.id ORDER BY l.v">;
    std::array<Cached::workspace_type,8> cache;rows=0;
    require(Cached{}.execute(db,[&](auto const& row){++rows;require(row.v=="7,t");},cache));require(rows==1);
    using Grouped=Q<"SELECT concat(n,true) AS v,count(*) AS c FROM t GROUP BY concat(n,true) ORDER BY v">;
    std::array<Grouped::workspace_type,8> groups;rows=0;
    require(Grouped{}.execute(db,[&](auto const& row){++rows;require(row.c==1 && (row.v=="7t" || row.v=="11t"));},groups));require(rows==2);
    using Retained=Q<"SELECT n::TEXT AS v FROM t WHERE id=1">;
    Retained::result_type saved{};require(Retained{}.execute(db,[&](auto const& row){saved=row;}));
    require(table.replace(1,{1,99,"a"}));require(saved.v && *saved.v=="7");
    table.scans=table.probes=0;
    require(Q<"SELECT concat(v,n) AS v FROM (SELECT id,n,v FROM t) s WHERE id=1">{}.execute(db,[&](auto const& row){require(row.v=="a99");}));
    require(table.scans==0 && table.probes==2);
    std::array<char,1> invalid{char(0xff)};require(table.replace(2,{2,11,std::string_view(invalid.data(),invalid.size())}));
    error.template operator()<"SELECT concat(v) FROM t">(ctdb::error::invalid_text_encoding);
    error.template operator()<"SELECT concat_ws(v,n) FROM t">(ctdb::error::invalid_text_encoding);
    durable_text();require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
