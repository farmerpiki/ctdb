#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v NUMERIC)",8>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert(*ctdb::decimal_value(4).square_root()==ctdb::decimal_value(2));
static_assert(*ctdb::detail::integer_square_root<ctdb::numeric_integer>("99980001",0)==ctdb::numeric_integer(9999));
using Integer=Q<"SELECT sqrt(4) AS v">;
using Exact=Q<"SELECT sqrt(4::NUMERIC) AS v">;
using Wide=Q<"SELECT sqrt(sum(id::BIGINT)) AS v FROM t">;
static_assert(std::same_as<decltype(Integer::result_type::v),ctdb::floating_value>);
static_assert(std::same_as<decltype(Exact::result_type::v),ctdb::decimal_value>);
static_assert(std::same_as<decltype(Wide::result_type::v),std::optional<ctdb::decimal_value>>);
void durable_roots() {
    char directory[]="/dev/shm/ctdb-roots-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<C,4096,8> db;require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,ctdb::decimal_value(4)}));require(db.insert<"t">({2,ctdb::decimal_value(-1)}));require(db.commit());
    using Reject=ctdb::sql::statement<"UPDATE t SET v=sqrt(v) RETURNING v",C>;
    Reject::workspace<8> rejected;unsigned rows{};auto const sequence=db.committed_sequence();
    auto const result=Reject{}.execute(db,{},rejected,[&](auto const&){++rows;});
    require(!result && result.error().record==ctdb::error::invalid_power_argument && rows==0);
    require(db.committed_sequence()==sequence && !db.in_transaction());
    using Update=ctdb::sql::statement<"UPDATE t SET v=sqrt(v) WHERE id=1 RETURNING v",C>;
    Update::workspace<8> work;require(Update{}.execute(db,{},work,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(2));}));require(rows==1);
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v==ctdb::decimal_value(2));}));
    require(db.get_table<"t">().with_key(2,[](auto const& row){require(row.v==ctdb::decimal_value(-1));}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    ctdb::table<T::row_type,8> table;
    require(table.insert({1,ctdb::decimal_value(4)}));require(table.insert({2,ctdb::decimal_value(9)}));require(table.insert({3,std::nullopt}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,v NUMERIC); INSERT INTO t VALUES(1,4),(2,9),(3,NULL);");
    allocation_probe::scope allocations;unsigned cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL>() {
        ++cases;
        if(script){std::println("\\echo CASE root_{}\n{};",cases,SQL.view());return;}
        if(oracle)std::println("CASE root_{}",cases);
        unsigned rows{};
        require(Q<SQL>{}.execute(db,[&](auto const& row){
            ++rows;auto const& value=ctdb::sql::detail::unbox(row.v);
            std::array<char,ctdb::decimal_value::text_capacity> buffer;
            auto const written=value.to_chars(buffer.data(),buffer.data()+buffer.size());require(written.ec==std::errc{});
            if(oracle)std::println("{}",std::string_view(buffer.data(),written.ptr));
        }));require(rows==1);
    };
    check.template operator()<"SELECT sqrt(1.000000000000003::numeric) AS v">();
    check.template operator()<"SELECT sqrt(1.000000000000004::numeric) AS v">();
    check.template operator()<"SELECT sqrt(96627521408608.56340355805::numeric) AS v">();
    check.template operator()<"SELECT sqrt(96627521408608.56340355806::numeric) AS v">();
    check.template operator()<"SELECT sqrt(515549506212297735.073688290367::numeric) AS v">();
    check.template operator()<"SELECT sqrt(515549506212297735.073688290368::numeric) AS v">();
    check.template operator()<"SELECT sqrt(8015491789940783531003294973900306::numeric) AS v">();
    check.template operator()<"SELECT sqrt(8015491789940783531003294973900307::numeric) AS v">();
    check.template operator()<"SELECT sqrt(2::NUMERIC) AS v">();
    check.template operator()<"SELECT sqrt(0::NUMERIC) AS v">();
    check.template operator()<"SELECT sqrt(0.0000::NUMERIC) AS v">();
    check.template operator()<"SELECT sqrt(0.0000000000000000000000000002::NUMERIC) AS v">();
    check.template operator()<"SELECT sqrt(1e100::NUMERIC) AS v">();
    check.template operator()<"SELECT sqrt(1e-100::NUMERIC) AS v">();
    check.template operator()<"SELECT sqrt(64) AS v">();
    check.template operator()<"SELECT sqrt(64::BIGINT) AS v">();
    check.template operator()<"SELECT sqrt(2::REAL) AS v">();
    check.template operator()<"SELECT sqrt('64') AS v">();
    check.template operator()<"SELECT sqrt('Infinity'::FLOAT8) AS v">();
    check.template operator()<"SELECT sqrt('NaN'::FLOAT8) AS v">();
    check.template operator()<"SELECT sqrt('-0'::FLOAT8) AS v">();
    check.template operator()<"SELECT cbrt(27) AS v">();
    check.template operator()<"SELECT cbrt(-27::FLOAT8) AS v">();
    check.template operator()<"SELECT cbrt(2::NUMERIC) AS v">();
    check.template operator()<"SELECT cbrt(2::REAL) AS v">();
    check.template operator()<"SELECT cbrt('-Infinity'::FLOAT8) AS v">();
    check.template operator()<"SELECT cbrt('NaN'::FLOAT8) AS v">();
    check.template operator()<"SELECT sqrt(v)+sqrt(v) AS v FROM t WHERE id=1">();
    check.template operator()<"SELECT sqrt(sum(v)) AS v FROM t">();
    check.template operator()<"SELECT sqrt(sum(id::BIGINT)) AS v FROM t">();
    check.template operator()<"SELECT sqrt(x) AS v FROM (SELECT v AS x FROM t WHERE id=2) q">();
    check.template operator()<"SELECT CASE WHEN v>0 THEN sqrt(v) ELSE 0 END AS v FROM t WHERE id=1">();
    check.template operator()<"SELECT |/ float8 '64' AS v">();
    check.template operator()<"SELECT ||/ float8 '27' AS v">();
    check.template operator()<"SELECT |/ 2::NUMERIC AS v">();
    check.template operator()<"SELECT |/ 9+7 AS v">();
    check.template operator()<"SELECT (|/ 9)+7 AS v">();
    check.template operator()<"SELECT ||/ -27 AS v">();
    require(cases==38);
    using Random=Q<"SELECT sqrt($1::NUMERIC) AS v">;
    std::uint64_t state=0x2b169daa95216835;
    for(unsigned i=0;i<128;++i) {
        ++cases;std::array<char,ctdb::decimal_value::text_capacity+8> input{};
        auto const length=i>=126?ctdb::decimal_value::precision:1+i%120;
        unsigned const scale=i>=126?(i==126?ctdb::decimal_value::precision:0):i%121;
        for(unsigned j=0;j<length;++j) {
            state^=state<<13;state^=state>>7;state^=state<<17;
            input[j]=static_cast<char>('0'+(j==0?1+state%9:state%10));
        }
        input[length]='e';input[length+1]='-';
        auto const end=std::to_chars(input.data()+length+2,input.data()+input.size(),scale);require(end.ec==std::errc{});
        std::string_view text(input.data(),end.ptr);
        if(script){std::println("\\echo CASE root_{}\nSELECT sqrt('{}'::NUMERIC);",cases,text);continue;}
        auto const value=ctdb::decimal_value::parse(text);require(value);
        if(oracle)std::println("CASE root_{}",cases);
        unsigned count{};require(Random{}.execute(db,{.p1=*value},[&](auto const& row){
            ++count;std::array<char,ctdb::decimal_value::text_capacity> output;
            auto const converted=ctdb::sql::detail::unbox(row.v).to_chars(output.data(),output.data()+output.size());require(converted.ec==std::errc{});
            if(oracle)std::println("{}",std::string_view(output.data(),converted.ptr));
        }));require(count==1);
    }
    require(cases==166);if(script || oracle)return 0;
    unsigned rows{};require(Q<"SELECT sqrt(NULL) AS v,cbrt(NULL) AS c">{}.execute(db,[&](auto const& row){++rows;require(!row.v && !row.c);}));require(rows==1);
    using Dynamic=Q<"SELECT sqrt($1::NUMERIC) AS v,cbrt($2) AS c">;
    rows=0;require(Dynamic{}.execute(db,{.p1=ctdb::decimal_value(9),.p2=ctdb::floating_value(27)},[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(3) && std::abs(ctdb::sql::detail::unbox(row.c).value-3)<1e-15);}));require(rows==1);
    auto reject=[&]<ctdb::sql::fixed_string SQL>() {rows=0;auto const r=Q<SQL>{}.execute(db,[&](auto const&){++rows;});require(!r && r.error()==ctdb::error::invalid_power_argument && rows==0);};
    reject.template operator()<"SELECT sqrt(-1::NUMERIC) AS v">();reject.template operator()<"SELECT sqrt(-1::FLOAT8) AS v">();
    reject.template operator()<"SELECT sqrt('-Infinity'::FLOAT8) AS v">();
    static_assert(Q<"SELECT sqrt(v) AS v FROM t WHERE id=1">::uses_primary_key_lookup);
    using Set=Q<"SELECT sqrt(v) AS v FROM t WHERE id=1 UNION ALL SELECT sqrt(v) AS v FROM t WHERE id=2">;
    std::array<Set::workspace_type,8> work;rows=0;require(Set{}.execute(db,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(rows==1?2:3));},work));require(rows==2);
    for(int i=0;i<10000;++i) {
        std::array<char,16> digits;auto const end=std::to_chars(digits.data(),digits.data()+digits.size(),i);
        auto const root=ctdb::detail::integer_square_root<ctdb::numeric_integer>(std::string_view(digits.data(),end.ptr),0);require(root);
        ctdb::numeric_integer squared,next;require(ctdb::numeric_integer::multiply(*root,*root,squared));
        require(ctdb::numeric_integer::add(*root,ctdb::numeric_integer(1),next));require(ctdb::numeric_integer::multiply(next,next,next));
        require(squared<=ctdb::numeric_integer(i) && next>ctdb::numeric_integer(i));
    }
    std::array<char,ctdb::decimal_value::text_capacity> boundary{};
    boundary[0]='0';boundary[1]='.';
    std::ranges::fill(std::span(boundary).subspan(2,ctdb::decimal_value::precision),'9');
    auto const almost_one=ctdb::decimal_value::parse(std::string_view(boundary.data(),2+ctdb::decimal_value::precision));require(almost_one);
    auto const near_one=almost_one->square_root();require(near_one && *near_one==*almost_one);
    auto const too_wide=ctdb::detail::integer_square_root<ctdb::numeric_integer>("1",2*ctdb::numeric_integer::decimal_capacity);
    require(!too_wide && too_wide.error()==std::errc::result_out_of_range);
    auto const tiny=ctdb::decimal_value::from_scaled(std::int64_t{1},ctdb::decimal_value::precision).square_root();require(tiny);
    rows=0;require(Q<"SELECT sqrt(v) AS v FROM t WHERE id=3">{}.execute(db,[&](auto const& row){++rows;require(!row.v);}));require(rows==1);
    using Groups=Q<"SELECT sqrt(v) AS v,count(*) AS n FROM t GROUP BY sqrt(v) ORDER BY v">;
    std::array<Groups::workspace_type,8> groups;rows=0;
    require(Groups{}.execute(db,[&](auto const& row){++rows;require(row.n==1);},groups));require(rows==3);
    durable_roots();
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
