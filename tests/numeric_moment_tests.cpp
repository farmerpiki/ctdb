#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,v NUMERIC,n BIGINT)",16>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
constexpr bool exact_moments() {
    ctdb::detail::numeric_moments a,b;
    if(!a.append(ctdb::decimal_value(1)) || !b.append(ctdb::decimal_value(3)) || !a.merge(b))return false;
    auto const pop=a.finish<false,false>();auto const sample=a.finish<true,false>();
    return pop && *pop && **pop==ctdb::decimal_value(1) && sample && *sample && **sample==ctdb::decimal_value(2);
}
static_assert(exact_moments());
using Type=Q<"SELECT var_pop(v) AS v,var_samp(n) AS n FROM t">;
static_assert(std::same_as<decltype(Type::result_type::v),std::optional<ctdb::decimal_value>>);
static_assert(std::same_as<decltype(Type::result_type::n),std::optional<ctdb::decimal_value>>);
template<class Row>void print_row(Row const& row) {
    bool first=true;
    template for(constexpr auto member:std::define_static_array(ctdb::detail::members<Row>())) {
        if(!first)std::print("|");
        first=false;
        auto const& field=row.[:member:];
        if(ctdb::sql::detail::present(field)) {
            auto const& value=ctdb::sql::detail::unbox(field);
            if constexpr(std::integral<std::remove_cvref_t<decltype(value)>>)std::print("{}",value);
            else {
                std::array<char,ctdb::decimal_value::text_capacity> buffer;
                auto const written=value.to_chars(buffer.data(),buffer.data()+buffer.size());require(written.ec==std::errc{});
                std::print("{}",std::string_view(buffer.data(),written.ptr));
            }
        }
    }
    std::println("");
}
using Shared=Q<"SELECT var_pop(v) AS v,var_samp(v) AS a,stddev_pop(v) AS b,stddev_samp(v) AS c,avg(v) AS d,avg(v) AS e FROM t HAVING stddev(v)>0">;
static_assert(Shared::moment_count==2);
using Separate=Q<"SELECT var_pop(v) AS v,var_pop(DISTINCT v) AS a,var_pop(v) FILTER (WHERE id<3) AS b FROM t">;
static_assert(Separate::moment_count==3);
void durable_moments() {
    char directory[]="/dev/shm/ctdb-moments-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<C,4096,16> db;require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,0,ctdb::decimal_value(1),-1}));require(db.insert<"t">({2,0,ctdb::decimal_value(3),1}));require(db.commit());
    using Insert=ctdb::sql::statement<"INSERT INTO t(id,g,v,n) SELECT 6,3,var_pop(v),0::BIGINT FROM t RETURNING v",C>;
    Insert::workspace<16> work;unsigned rows{};
    require(Insert{}.execute(db,{},work,[&](auto const& row){++rows;require(row.v && *row.v==ctdb::decimal_value(1));}));require(rows==1);
    auto const sequence=db.committed_sequence();rows=0;
    using Reject=ctdb::sql::statement<"INSERT INTO t(id,g,v,n) SELECT 7,3,var_pop(x),0::BIGINT FROM (VALUES(1e140::NUMERIC),(-1e140::NUMERIC)) q(x) RETURNING v",C>;
    Reject::workspace<16> rejected;auto const result=Reject{}.execute(db,{},rejected,[&](auto const&){++rows;});
    require(!result && result.error().record==ctdb::error::numeric_overflow && rows==0);
    require(db.committed_sequence()==sequence && !db.in_transaction());
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"t">().with_key(6,[](auto const& row){require(row.v && *row.v==ctdb::decimal_value(1));}));
    require(!db.get_table<"t">().with_key(7,[](auto const&){}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    ctdb::table<T::row_type,16> table;
    constexpr std::array<std::string_view,4> values{"1.00","3.000","5","-2.5"};
    for(int i=0;i<4;++i)require(table.insert({i+1,i/2,*ctdb::decimal_value::parse(values[i]),2*i-3}));
    require(table.insert({5,2,std::nullopt,std::nullopt}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER,v NUMERIC,n BIGINT); INSERT INTO t VALUES(1,0,1.00,-3),(2,0,3.000,-1),(3,1,5,1),(4,1,-2.5,3),(5,2,NULL,NULL);");
    allocation_probe::scope allocations;unsigned cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL>() {
        ++cases;if(script){std::println("\\echo CASE moment_{}\n{};",cases,SQL.view());return;}
        if(oracle)std::println("CASE moment_{}",cases);
        std::array<typename Q<SQL>::workspace_type,16> work;
        unsigned rows{};require(Q<SQL>{}.execute(db,[&](auto const& row){
            ++rows;if(oracle)print_row(row);
        },work));require(rows==1);
    };
    check.template operator()<"SELECT var_pop(v) AS v FROM t">();
    check.template operator()<"SELECT var_samp(v) AS v FROM t">();
    check.template operator()<"SELECT stddev_pop(v) AS v FROM t">();
    check.template operator()<"SELECT stddev_samp(v) AS v FROM t">();
    check.template operator()<"SELECT variance(v) AS v FROM t">();
    check.template operator()<"SELECT stddev(v) AS v FROM t">();
    check.template operator()<"SELECT var_pop(n) AS v FROM t">();
    check.template operator()<"SELECT stddev_samp(n) AS v FROM t">();
    check.template operator()<"SELECT var_samp(id) AS v FROM t">();
    check.template operator()<"SELECT stddev_pop(id::SMALLINT) AS v FROM t">();
    check.template operator()<"SELECT var_pop(v) AS v FROM t WHERE id=1">();
    check.template operator()<"SELECT var_samp(v) AS v FROM t WHERE id=1">();
    check.template operator()<"SELECT stddev_pop(v) AS v FROM t WHERE id=1">();
    check.template operator()<"SELECT stddev_samp(v) AS v FROM t WHERE id=1">();
    check.template operator()<"SELECT var_pop(v) AS v FROM t WHERE FALSE">();
    check.template operator()<"SELECT stddev_samp(v) AS v FROM t WHERE id=5">();
    check.template operator()<"SELECT var_pop(1.0::NUMERIC) AS v">();
    check.template operator()<"SELECT stddev_samp(1.0::NUMERIC) AS v">();
    check.template operator()<"SELECT var_pop(v) FILTER (WHERE v>0) AS v FROM t">();
    check.template operator()<"SELECT stddev_samp(v) FILTER (WHERE id<3) AS v FROM t">();
    check.template operator()<"SELECT var_pop(DISTINCT g) AS v FROM t">();
    check.template operator()<"SELECT stddev_samp(DISTINCT v) AS v FROM t">();
    check.template operator()<"SELECT var_pop(v*2) AS v FROM t">();
    check.template operator()<"SELECT stddev_pop(v+1) AS v FROM t">();
    check.template operator()<"SELECT var_samp(x) AS v FROM (SELECT v AS x FROM t) q">();
    check.template operator()<"SELECT var_pop(v) AS v FROM t HAVING stddev_samp(v)>0">();
    check.template operator()<"SELECT var_pop(x) AS v FROM (VALUES(10000000000000000000000000000000000000000::NUMERIC),(10000000000000000000000000000000000000001::NUMERIC)) q(x)">();
    check.template operator()<"SELECT stddev_samp(x) AS v FROM (VALUES(10000000000000000000000000000000000000000::NUMERIC),(10000000000000000000000000000000000000001::NUMERIC)) q(x)">();
    check.template operator()<"SELECT stddev_pop(x) AS v FROM (VALUES(1e140::NUMERIC),(-1e140::NUMERIC)) q(x)">();
    check.template operator()<"SELECT var_samp(x) AS v FROM (VALUES(0.00000000000000000000000000000000000000001::NUMERIC),(0.00000000000000000000000000000000000000003::NUMERIC)) q(x)">();
    check.template operator()<"SELECT var_pop(v) AS v,var_samp(v) AS a,stddev_pop(v) AS b,stddev_samp(v) AS c,avg(v) AS d,avg(v) AS e FROM t HAVING stddev(v)>0">();
    check.template operator()<"SELECT var_pop(DISTINCT v) AS v,var_samp(DISTINCT v) AS a,stddev_pop(DISTINCT v) AS b,stddev_samp(DISTINCT v) AS c FROM t">();
    check.template operator()<"SELECT var_pop(v) AS v,var_pop(DISTINCT v) AS a,var_pop(v) FILTER (WHERE id<3) AS b FROM t">();
    check.template operator()<"WITH a AS (SELECT var_pop(v) AS v FROM t) SELECT v FROM a">();
    check.template operator()<"SELECT var_samp(x) AS v FROM (VALUES(9223372036854775807::BIGINT),(9223372036854775806::BIGINT)) q(x)">();
    check.template operator()<"SELECT var_pop(x::NUMERIC) AS v FROM (VALUES(7.8::REAL),(99.097::REAL),(0.09561::REAL),(324.78::REAL)) q(x)">();
    check.template operator()<"SELECT var_samp(x::NUMERIC) AS v FROM (VALUES(7.8::REAL),(99.097::REAL),(0.09561::REAL),(324.78::REAL)) q(x)">();
    check.template operator()<"SELECT stddev_pop(x::NUMERIC) AS v FROM (VALUES(7.8::REAL),(99.097::REAL),(0.09561::REAL),(324.78::REAL)) q(x)">();
    check.template operator()<"SELECT stddev_samp(x::NUMERIC) AS v FROM (VALUES(7.8::REAL),(99.097::REAL),(0.09561::REAL),(324.78::REAL)) q(x)">();
    check.template operator()<"SELECT var_pop(v::FLOAT8) AS v,var_samp(v::FLOAT8) AS a,stddev_pop(v::FLOAT8) AS b,stddev_samp(v::FLOAT8) AS c FROM t">();
    check.template operator()<"SELECT var_pop(DISTINCT v::REAL) AS v,stddev_samp(DISTINCT v::REAL) AS a FROM t">();
    check.template operator()<"SELECT 1.2345678::REAL::NUMERIC AS v">();
    check.template operator()<"SELECT 1.2345678901234567::FLOAT8::NUMERIC AS v">();
    check.template operator()<"SELECT (1::FLOAT8/3)::NUMERIC AS v">();
    check.template operator()<"SELECT '-0'::FLOAT8::NUMERIC AS v">();
    check.template operator()<"SELECT 1e120::FLOAT8::NUMERIC AS v">();
    check.template operator()<"SELECT 1e-120::FLOAT8::NUMERIC AS v">();
    require(cases==47);
    using Random=Q<"SELECT var_pop(x) AS v,var_samp(x) AS a,stddev_pop(x) AS b,stddev_samp(x) AS c FROM (VALUES($1::NUMERIC),($2::NUMERIC)) q(x)">;
    static_assert(Random::moment_count==1);
    std::uint64_t state=0x75a09cbb591d331f;
    for(unsigned i=0;i<64;++i) {
        ++cases;std::array<std::array<char,64>,2> inputs{};std::array<std::string_view,2> text;
        for(unsigned k=0;k<2;++k) {
            auto cursor=inputs[k].data();if((i+k)%2)*cursor++='-';
            for(unsigned j=0;j<1+i%35;++j) {
                state^=state<<13;state^=state>>7;state^=state<<17;
                *cursor++=static_cast<char>('0'+(j?state%10:1+state%9));
            }
            *cursor++='e';*cursor++='-';
            auto const end=std::to_chars(cursor,inputs[k].data()+inputs[k].size(),(i*(k?7:1))%31);require(end.ec==std::errc{});
            text[k]={inputs[k].data(),end.ptr};
        }
        if(script){std::println("\\echo CASE moment_{}\nSELECT var_pop(x),var_samp(x),stddev_pop(x),stddev_samp(x) FROM (VALUES('{}'::NUMERIC),('{}'::NUMERIC)) q(x);",cases,text[0],text[1]);continue;}
        if(oracle)std::println("CASE moment_{}",cases);
        auto const first=ctdb::decimal_value::parse(text[0]),second=ctdb::decimal_value::parse(text[1]);require(first && second);
        unsigned rows{};require(Random{}.execute(db,{.p1=*first,.p2=*second},[&](auto const& row){++rows;if(oracle)print_row(row);}));require(rows==1);
    }
    require(cases==111);if(script || oracle)return 0;
    unsigned rows{};
    require(Q<"SELECT var_pop(v) AS v FROM t WHERE id<3">{}.execute(db,[&](auto const& row){++rows;require(row.v && *row.v==ctdb::decimal_value(1));}));require(rows==1);
    static_assert(Q<"SELECT var_pop(v) AS v FROM t WHERE id=1">::uses_primary_key_lookup);
    using Groups=Q<"SELECT g,var_pop(v) AS v,stddev_samp(v) AS s FROM t GROUP BY g ORDER BY g">;
    std::array<Groups::workspace_type,16> groups;rows=0;
    require(Groups{}.execute(db,[&](auto const& row){++rows;require(row.g==static_cast<int>(rows-1));if(row.g==0)require(row.v && *row.v==ctdb::decimal_value(1));if(row.g==2)require(!row.v && !row.s);},groups));require(rows==3);
    durable_moments();
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
