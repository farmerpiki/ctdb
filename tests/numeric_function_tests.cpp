#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v NUMERIC,n INTEGER)",8>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
constexpr bool quantization() {
    auto const v=ctdb::decimal_value::parse("-123.450");
    if(!v)return false;
    auto const a=v->truncated(-1),b=v->rounded(-1);
    auto const c=ctdb::detail::numeric_function_value<ctdb::numeric_operation::floor,ctdb::decimal_value>(*v);
    return a && b && c && *a==ctdb::decimal_value(-120) && *b==ctdb::decimal_value(-120) && *c==ctdb::decimal_value(-124);
}
static_assert(quantization());
void durable_quantization() {
    char directory[]="/dev/shm/ctdb-numeric-functions-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<C,4096,8> db;
    require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,*ctdb::decimal_value::parse("-5.50"),1}));
    require(db.insert<"t">({2,*ctdb::decimal_value::parse("9.99"),1000}));require(db.commit());
    using Update=ctdb::sql::statement<"UPDATE t SET v=trunc(v,n) RETURNING ceil(v) AS v",C>;
    Update::workspace<8> update;unsigned rows{};
    auto const sequence=db.committed_sequence();
    auto const rejected=Update{}.execute(db,{},update,[&](auto const&){++rows;});
    require(!rejected && rejected.error().record==ctdb::error::numeric_overflow && rows==0);
    require(db.committed_sequence()==sequence && !db.in_transaction());
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v==*ctdb::decimal_value::parse("-5.50"));}));
    using With=ctdb::sql::statement<"WITH a AS (UPDATE t SET v=floor(v) WHERE id=1 RETURNING id,v) SELECT sign(v) AS v FROM a",C>;
    With::workspace<8> with;
    require(With{}.execute(db,{},with,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(-1));}));require(rows==1);
    using Insert=ctdb::sql::statement<"INSERT INTO t VALUES(3,ceil(2.1),0) RETURNING trunc(v,1) AS v",C>;
    Insert::workspace<8> insert;rows=0;
    require(Insert{}.execute(db,{},insert,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(3));}));require(rows==1);
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v==ctdb::decimal_value(-6));}));
    require(db.get_table<"t">().with_key(3,[](auto const& row){require(row.v==ctdb::decimal_value(3));}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    ctdb::table<T::row_type,8> table;
    require(table.insert({1,*ctdb::decimal_value::parse("-5.50"),1}));
    require(table.insert({2,*ctdb::decimal_value::parse("9.99"),1000}));
    require(table.insert({3,std::nullopt,0}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,v NUMERIC,n INTEGER); INSERT INTO t VALUES(1,-5.50,1),(2,9.99,1000),(3,NULL,0);");
    allocation_probe::scope allocations;
    unsigned cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL>(std::string_view expected) {
        ++cases;
        if(script){std::println("\\echo CASE numeric_{}\n{};",cases,SQL.view());return;}
        if(oracle)std::println("CASE numeric_{}",cases);
        unsigned rows{};
        require(Q<SQL>{}.execute(db,[&](auto const& row){
            ++rows;
            auto const& value=ctdb::sql::detail::unbox(row.v);
            std::array<char,ctdb::decimal_value::text_capacity> buffer;
            auto const converted=value.to_chars(buffer.data(),buffer.data()+buffer.size());require(converted.ec==std::errc{});
            auto const text=std::string_view(buffer.data(),converted.ptr);require(text==expected);
            if(oracle)std::println("{}",text);
        }));require(rows==1);
    };
    check.template operator()<"SELECT floor(-5.5) AS v">("-6");
    check.template operator()<"SELECT ceil(-5.5) AS v">("-5");
    check.template operator()<"SELECT ceiling(9.5) AS v">("10");
    check.template operator()<"SELECT trunc(-5.5) AS v">("-5");
    check.template operator()<"SELECT trunc(123.456,2) AS v">("123.45");
    check.template operator()<"SELECT trunc(-123.456,-1) AS v">("-120");
    check.template operator()<"SELECT trunc(123,-1) AS v">("120");
    check.template operator()<"SELECT round(125,-1) AS v">("130");
    check.template operator()<"SELECT trunc(1.2,4) AS v">("1.2000");
    check.template operator()<"SELECT trunc(1.2,-2147483648) AS v">("0");
    check.template operator()<"SELECT sign(-5.5) AS v">("-1");
    check.template operator()<"SELECT sign(0) AS v">("0");
    check.template operator()<"SELECT sign(3::BIGINT) AS v">("1");
    check.template operator()<"SELECT floor(-5.5::REAL) AS v">("-6");
    check.template operator()<"SELECT round(2.5::REAL) AS v">("2");
    check.template operator()<"SELECT trunc(-2.9::FLOAT8) AS v">("-2");
    check.template operator()<"SELECT ceil('Infinity'::FLOAT8) AS v">("Infinity");
    check.template operator()<"SELECT floor('-Infinity'::FLOAT8) AS v">("-Infinity");
    check.template operator()<"SELECT trunc('NaN'::FLOAT8) AS v">("NaN");
    check.template operator()<"SELECT sign('NaN'::FLOAT8) AS v">("0");
    check.template operator()<"SELECT sign('-Infinity'::FLOAT8) AS v">("-1");
    check.template operator()<"SELECT floor('2.9') AS v">("2");
    check.template operator()<"SELECT ceil(v)+floor(v) AS v FROM t WHERE id=1">("-11");
    check.template operator()<"SELECT trunc(sum(v),1) AS v FROM t WHERE id<3">("4.4");
    check.template operator()<"SELECT trunc(sum(id::BIGINT),-1) AS v FROM t">("0");
    check.template operator()<"SELECT CASE WHEN v<0 THEN floor(v) ELSE ceil(v) END AS v FROM t WHERE id=1">("-6");
    check.template operator()<"SELECT floor(x) AS v FROM (SELECT trunc(v,1) AS x FROM t WHERE id=1) q">("-6");
    require(cases==27);
    if(script || oracle)return 0;
    using Real=Q<"SELECT floor(1::REAL) AS v,round(1::REAL) AS r">;
    static_assert(std::same_as<decltype(Real::result_type::v),ctdb::floating_value>);
    static_assert(std::same_as<decltype(Real::result_type::r),ctdb::floating_value>);
    unsigned rows{};
    require(Q<"SELECT floor(NULL) AS v,trunc(NULL,2) AS t,sign(NULL::NUMERIC) AS s">{}.execute(db,[&](auto const& row){++rows;require(!row.v && !row.t && !row.s);}));require(rows==1);
    rows=0;
    auto const rejected=Q<"SELECT trunc(v,n) AS v FROM t ORDER BY id">{}.execute(db,[&](auto const&){++rows;});
    require(!rejected && rejected.error()==ctdb::error::numeric_overflow && rows==0);
    auto const zero=ctdb::detail::numeric_function_value<ctdb::numeric_operation::truncate,ctdb::floating_value>(ctdb::floating_value(-0.1));
    require(zero && zero->value==0 && std::signbit(zero->value));
    using Dynamic=Q<"SELECT trunc($1::NUMERIC,$2) AS v">;
    rows=0;require(Dynamic{}.execute(db,{.p1=*ctdb::decimal_value::parse("-123.456"),.p2=-1},[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(-120));}));require(rows==1);
    using Set=Q<"SELECT floor(v) AS v FROM t WHERE id=1 UNION ALL SELECT ceil(v) AS v FROM t WHERE id=1">;
    std::array<Set::workspace_type,8> work;rows=0;
    require(Set{}.execute(db,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(-6) || row.v==ctdb::decimal_value(-5));},work));require(rows==2);
    static_assert(Q<"SELECT floor(v) AS v FROM t WHERE id=1">::uses_primary_key_lookup);
    using Groups=Q<"SELECT floor(v) AS v,count(*) AS n FROM t WHERE v IS NOT NULL GROUP BY floor(v) ORDER BY v">;
    std::array<Groups::workspace_type,8> groups;rows=0;
    require(Groups{}.execute(db,[&](auto const& row){++rows;require(row.n==1);require(row.v==ctdb::decimal_value(rows==1?-6:9));},groups));require(rows==2);
    durable_quantization();
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
