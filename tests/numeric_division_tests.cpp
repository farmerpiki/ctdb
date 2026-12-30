#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v BIGINT,n NUMERIC,d INTEGER)",8>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
constexpr bool exact_division() {
    auto const huge=ctdb::decimal_value::parse("1e143"),tiny=ctdb::decimal_value::parse("1e-144");
    if(!huge || !tiny)return false;
    ctdb::decimal_value remainder(42);
    auto const quotient=ctdb::decimal_value::integral_quotient(*tiny,*huge);
    return quotient && *quotient==ctdb::decimal_value{} &&
        ctdb::decimal_value::modulo(*huge,*tiny,remainder) && remainder==ctdb::decimal_value{} &&
        !ctdb::decimal_value::integral_quotient(*huge,*tiny) &&
        ctdb::decimal_value::integral_quotient(ctdb::decimal_value(-7),ctdb::decimal_value(3))==ctdb::decimal_value(-2);
}
static_assert(exact_division());
void durable_division() {
    char directory[]="/dev/shm/ctdb-numeric-division-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<C,4096,8> db;require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,7,ctdb::decimal_value(7),3}));require(db.insert<"t">({2,11,ctdb::decimal_value(11),0}));require(db.commit());
    using Update=ctdb::sql::statement<"UPDATE t SET n=div(n,d) RETURNING n",C>;
    Update::workspace<8> update;unsigned rows{};auto const sequence=db.committed_sequence();
    auto const rejected=Update{}.execute(db,{},update,[&](auto const&){++rows;});
    require(!rejected && rejected.error().record==ctdb::error::division_by_zero && rows==0);
    require(db.committed_sequence()==sequence && !db.in_transaction());
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.n==ctdb::decimal_value(7));}));
    using With=ctdb::sql::statement<"WITH a AS (UPDATE t SET n=div(n,d) WHERE id=1 RETURNING id,n) SELECT n/2 AS v FROM a",C>;
    With::workspace<8> with;require(With{}.execute(db,{},with,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(1));}));require(rows==1);
    using Insert=ctdb::sql::statement<"INSERT INTO t VALUES(3,1,div(-7.5,2),2) RETURNING n%2 AS v",C>;
    Insert::workspace<8> insert;rows=0;require(Insert{}.execute(db,{},insert,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(-1));}));require(rows==1);
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.n==ctdb::decimal_value(2));}));
    require(db.get_table<"t">().with_key(3,[](auto const& row){require(row.n==ctdb::decimal_value(-3));}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";require(argc==1 || script || oracle);
    ctdb::table<T::row_type,8> table;
    require(table.insert({1,7,*ctdb::decimal_value::parse("7.5"),3}));
    require(table.insert({2,11,*ctdb::decimal_value::parse("11.5"),0}));require(table.insert({3,std::nullopt,std::nullopt,2}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,v BIGINT,n NUMERIC,d INTEGER); INSERT INTO t VALUES(1,7,7.5,3),(2,11,11.5,0),(3,NULL,NULL,2);");
    allocation_probe::scope allocations;unsigned cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL>(std::string_view expected) {
        ++cases;
        if(script){std::println("\\echo CASE division_{}\n{};",cases,SQL.view());return;}
        if(oracle)std::println("CASE division_{}",cases);
        unsigned rows{};require(Q<SQL>{}.execute(db,[&](auto const& row){
            ++rows;std::array<char,ctdb::decimal_value::text_capacity> buffer;
            auto const written=ctdb::sql::detail::unbox(row.v).to_chars(buffer.data(),buffer.data()+buffer.size());require(written.ec==std::errc{});
            auto const text=std::string_view(buffer.data(),written.ptr);require(text==expected);if(oracle)std::println("{}",text);
        }));require(rows==1);
    };
    check.template operator()<"SELECT sum(v)/4 AS v FROM t">("4.5000000000000000");
    check.template operator()<"SELECT 4/sum(v) AS v FROM t">("0.22222222222222222222");
    check.template operator()<"SELECT sum(v)%4 AS v FROM t">("2");
    check.template operator()<"SELECT mod(sum(v),-4) AS v FROM t">("2");
    check.template operator()<"SELECT (-sum(v))%4 AS v FROM t">("-2");
    check.template operator()<"SELECT sum(v)/sum(v) AS v FROM t">("1.00000000000000000000");
    check.template operator()<"SELECT sum(v)+0.5 AS v FROM t">("18.5");
    check.template operator()<"SELECT 0.5+sum(v) AS v FROM t">("18.5");
    check.template operator()<"SELECT 0.5-sum(v) AS v FROM t">("-17.5");
    check.template operator()<"SELECT sum(v)*0.5 AS v FROM t">("9.0");
    check.template operator()<"SELECT div(sum(v),4) AS v FROM t">("4");
    check.template operator()<"SELECT div(-7.5,2) AS v">("-3");
    check.template operator()<"SELECT div(7.5,-2) AS v">("-3");
    check.template operator()<"SELECT div(-7.5,-2) AS v">("3");
    check.template operator()<"SELECT div(7,2) AS v">("3");
    check.template operator()<"SELECT div('7.5','2') AS v">("3");
    check.template operator()<"SELECT mod(7.50,2.0) AS v">("1.50");
    check.template operator()<"SELECT mod(-7.50,-2.0) AS v">("-1.50");
    check.template operator()<"SELECT div(1e-100,1e100) AS v">("0");
    check.template operator()<"SELECT mod(1e100,1e-100) AS v">("0.0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000");
    check.template operator()<"SELECT div(999999999999999999999::NUMERIC,1000000000000000000000) AS v">("0");
    check.template operator()<"SELECT mod(999999999999999999999::NUMERIC,1000000000000000000000) AS v">("999999999999999999999");
    check.template operator()<"SELECT div(-9999999999999999999999::NUMERIC,1000000000000000000000) AS v">("-9");
    check.template operator()<"SELECT div(n,d) AS v FROM t WHERE id=1">("2");
    check.template operator()<"SELECT CASE WHEN sum(v)>0 THEN sum(v)/4 ELSE 0.5 END AS v FROM t">("4.5000000000000000");
    check.template operator()<"SELECT coalesce(sum(v),0.5) AS v FROM t">("18");
    check.template operator()<"SELECT coalesce(0.5,sum(v)) AS v FROM t">("0.5");
    check.template operator()<"SELECT div(x,2) AS v FROM (SELECT sum(v) AS x FROM t) s">("9");
    check.template operator()<"SELECT nullif(sum(v),0.5) AS v FROM t">("18");
    check.template operator()<"SELECT greatest(sum(v),0.5) AS v FROM t">("18");
    check.template operator()<"SELECT least(0.5,sum(v)) AS v FROM t">("0.5");
    check.template operator()<"SELECT div(9223372036854775808,3) AS v">("3074457345618258602");
    check.template operator()<"SELECT mod(-9223372036854775809,3) AS v">("0");
    check.template operator()<"SELECT div(1.00000000000000000000001,1) AS v">("1");
    check.template operator()<"SELECT 1.5::FLOAT8+2.0 AS v">("3.5");
    check.template operator()<"SELECT 2.0+1.5::FLOAT8 AS v">("3.5");
    check.template operator()<"SELECT div(' 7.5 ',' +2 ') AS v">("3");
    check.template operator()<"SELECT - 9223372036854775809 AS v">("-9223372036854775809");
    check.template operator()<"SELECT div(- /* sign */ 9223372036854775809,3) AS v">("-3074457345618258603");
    check.template operator()<"SELECT div(- 9223372036854775808,3) AS v">("-3074457345618258602");
    require(cases==40);if(script || oracle)return 0;
    using Divide=Q<"SELECT sum(v)/4 AS v FROM t">;using Remainder=Q<"SELECT sum(v)%4 AS v FROM t">;
    static_assert(std::same_as<decltype(Divide::result_type::v),std::optional<ctdb::decimal_value>>);
    static_assert(std::same_as<decltype(Remainder::result_type::v),std::optional<ctdb::numeric_integer>>);
    static_assert(Q<"SELECT div(n,d) AS v FROM t WHERE id=1">::uses_primary_key_lookup);
    unsigned rows{};
    require(Q<"SELECT div(NULL,0) AS v,sum(v)/NULL AS n FROM t">{}.execute(db,[&](auto const& row){++rows;require(!row.v && !row.n);}));require(rows==1);
    auto error=[&]<ctdb::sql::fixed_string SQL>(ctdb::error expected) {
        rows=0;auto const result=Q<SQL>{}.execute(db,[&](auto const&){++rows;});require(!result && result.error()==expected && rows==0);
    };
    error.template operator()<"SELECT div(n,d) AS v FROM t ORDER BY id">(ctdb::error::division_by_zero);
    error.template operator()<"SELECT sum(v)/0 AS v FROM t">(ctdb::error::division_by_zero);
    error.template operator()<"SELECT mod(sum(v),0) AS v FROM t">(ctdb::error::division_by_zero);
    error.template operator()<"SELECT (2147483647+1)/1.0 AS v">(ctdb::error::numeric_overflow);
    error.template operator()<"SELECT div(1e143,1e-144) AS v">(ctdb::error::numeric_overflow);
    using Dynamic=Q<"SELECT div($1::NUMERIC,$2) AS v">;
    rows=0;require(Dynamic{}.execute(db,{.p1=*ctdb::decimal_value::parse("-7.5"),.p2=ctdb::decimal_value(2)},[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(-3));}));require(rows==1);
    ctdb::decimal_value alias=*ctdb::decimal_value::parse("7.50");require(ctdb::decimal_value::modulo(alias,ctdb::decimal_value(2),alias));require(alias==*ctdb::decimal_value::parse("1.50"));
    auto unchanged=alias;require(!ctdb::decimal_value::modulo(alias,ctdb::decimal_value{},alias));require(alias==unchanged);
    rows=0;require(Q<"SELECT id FROM t WHERE id=9223372036854775808">{}.execute(db,[&](auto const&){++rows;}));require(rows==0);
    using Inferred=Q<"SELECT div($1,2) AS v">;
    static_assert(std::same_as<decltype(Inferred::parameters::p1),std::optional<ctdb::decimal_value>>);
    rows=0;require(Inferred{}.execute(db,{.p1=*ctdb::decimal_value::parse("7.5")},[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(3));}));require(rows==1);
    using Set=Q<"SELECT sum(v) AS v FROM t UNION ALL SELECT 0.5 AS v">;
    std::array<Set::workspace_type,8> set_work;rows=0;
    require(Set{}.execute(db,[&](auto const& row){++rows;require(row.v==ctdb::decimal_value(18) || row.v==*ctdb::decimal_value::parse("0.5"));},set_work));require(rows==2);
    using Groups=Q<"SELECT div(n,2) AS v,count(*) AS c FROM t WHERE n IS NOT NULL GROUP BY div(n,2) ORDER BY v">;
    std::array<Groups::workspace_type,8> group_work;rows=0;
    require(Groups{}.execute(db,[&](auto const& row){++rows;require(row.c==1 && row.v==ctdb::decimal_value(rows==1?3:5));},group_work));require(rows==2);
    error.template operator()<"SELECT div('bad',2) AS v">(ctdb::error::invalid_text_representation);
    durable_division();require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
