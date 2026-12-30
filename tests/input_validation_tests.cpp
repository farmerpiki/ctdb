#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,b BOOLEAN)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert(ctdb::sql::detail::validate_input(" 1 3  5 ",ctdb::sql::detail::data_type::int2vector));
void seed(auto& db) {
    require(db.template insert<"t">({1,"true",true}));require(db.template insert<"t">({2,"OFF",false}));
    require(db.template insert<"t">({3,"junk",{}}));require(db.template insert<"t">({4,"50000",true}));
    require(db.template insert<"t">({5,"",false}));require(db.template insert<"t">({6,{},{}}));
}
template<class Query>void run(auto const& db,auto callback) {
    std::array<typename Query::workspace_type,64> scratch;
    require(Query{}.execute(db.view(),callback,scratch));
}
void emit_row(auto const& row) {
    bool first=true;
    template for(constexpr auto field:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
        if(!first)std::print("|");
        first=false;
        auto const& value=row.[:field:];
        if(ctdb::detail::present(value)) {
            auto const& scalar=ctdb::detail::unbox(value);
            if constexpr(std::same_as<std::remove_cvref_t<decltype(scalar)>,ctdb::internal_char>)std::print("{}",ctdb::detail::internal_char_text(scalar).raw());
            else if constexpr(std::same_as<std::remove_cvref_t<decltype(scalar)>,ctdb::decimal_value> || std::same_as<std::remove_cvref_t<decltype(scalar)>,ctdb::floating_value>) {
                std::array<char,ctdb::decimal_value::text_capacity> buffer;auto const converted=scalar.to_chars(buffer.data(),buffer.data()+buffer.size());require(converted.ec==std::errc{});std::print("{}",std::string_view(buffer.data(),converted.ptr));
            }
            else if constexpr(std::same_as<std::remove_cvref_t<decltype(scalar)>,bool>)std::print("{}",scalar?"t":"f");
            else if constexpr(ctdb::detail::owned_text_type(^^std::remove_cvref_t<decltype(scalar)>))std::print("{}",scalar.raw());
            else std::print("{}",scalar);
        }
    }
    std::println();
}
int main(int argc,char** argv) {
    ctdb::database<C,16> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES(1,'true',true),(2,'OFF',false),(3,'junk',NULL),(4,'50000',true),(5,'',false),(6,NULL,NULL);",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());else run<Q<SQL>>(db,[](auto const& row){emit_row(row);});
        };
        compare.template operator()<"SELECT a.b,b.b,booleq(a.b,b.b),boolne(a.b,b.b) FROM t a CROSS JOIN t b">("boolean_truth_table");
        compare.template operator()<"SELECT booleq('yes','1'),boolne('no','0'),booleq(NULL,true),boolne(NULL,false)">("unknown_arguments");
        compare.template operator()<"SELECT id,pg_input_is_valid(v,'boolean') FROM t ORDER BY id">("ordered_runtime_boolean");
        compare.template operator()<"SELECT id,pg_input_is_valid(v,'int2'),pg_input_is_valid(v,'int8') FROM t ORDER BY id">("ordered_runtime_integers");
        compare.template operator()<"SELECT pg_input_is_valid(v,'bool') AS ok,count(*) FROM t GROUP BY pg_input_is_valid(v,'bool') ORDER BY ok">("ordered_grouping");
        compare.template operator()<"SELECT count(DISTINCT pg_input_is_valid(v,'bool')) FROM t">("distinct_validity");
        compare.template operator()<"WITH x AS (SELECT id,v FROM t) SELECT id FROM x WHERE pg_input_is_valid(v,'bool') ORDER BY id">("ordered_filter");
        compare.template operator()<"WITH x AS (SELECT pg_input_is_valid(v,'bool') AS ok FROM t) SELECT ok FROM x UNION SELECT true">("set_cte");
        compare.template operator()<"SELECT pg_input_is_valid('é  ','varchar(1)'),pg_input_is_valid('éa','varchar(1)'),pg_input_is_valid(NULL,'text')">("text_width");
        compare.template operator()<"SELECT pg_input_is_valid('32767','int2'),pg_input_is_valid('32768','int2'),pg_input_is_valid('-32768','int2'),pg_input_is_valid('-32769','int2')">("integer_bounds");
        compare.template operator()<"SELECT * FROM pg_input_error_info('junk','bool')">("boolean_error");
        compare.template operator()<"SELECT * FROM pg_input_error_info('tr''ue','bool')">("quoted_message");
        compare.template operator()<"SELECT * FROM pg_input_error_info('true','bool')">("valid_info");
        compare.template operator()<"SELECT * FROM pg_input_error_info(NULL,'bool')">("null_info");
        compare.template operator()<"SELECT * FROM pg_input_error_info('50000','int2')">("overflow_info");
        compare.template operator()<"SELECT * FROM pg_input_error_info('nope','int8')">("integer_info");
        compare.template operator()<"SELECT e.m,e.c FROM pg_input_error_info('junk','bool') AS e(m,d,h,c) WHERE e.c='22P02'">("info_alias_filter");
        compare.template operator()<"WITH e AS (SELECT * FROM pg_input_error_info('junk','bool')) SELECT upper(message),sql_error_code FROM e">("info_cte");
        compare.template operator()<"SELECT e.sql_error_code,t.id FROM (pg_input_error_info('junk','bool') e JOIN t ON t.id=1) ORDER BY t.id">("ordered_info_join");
        compare.template operator()<"SELECT a.sql_error_code,b.sql_error_code FROM pg_input_error_info('junk','bool') a CROSS JOIN pg_input_error_info('50000','int2') b">("two_sources");
        compare.template operator()<"SELECT * FROM pg_input_error_info('abcde','varchar(4)')">("varchar_error");
        compare.template operator()<"SELECT * FROM pg_input_error_info('éa','character varying(1)')">("varchar_unicode_error");
        compare.template operator()<"SELECT * FROM pg_input_error_info('é  ','varchar(1)')">("varchar_spaces");
        compare.template operator()<"SELECT * FROM pg_input_error_info('unbounded','varchar')">("varchar_unbounded");
        compare.template operator()<"SELECT * FROM pg_input_error_info('text','text')">("text_info");
        compare.template operator()<"WITH e AS (SELECT * FROM pg_input_error_info('abcde','varchar(4)')) SELECT upper(message),sql_error_code FROM e WHERE sql_error_code='22001'">("varchar_info_cte");
        compare.template operator()<"SELECT CAST('ab' AS CHAR(4)),CAST('éab' AS CHARACTER(2)),CAST('é' AS CHAR(4)),CAST(NULL AS CHAR(3)),CAST(true AS CHAR(3))">("char_casts");
        compare.template operator()<"SELECT char 'abc',CAST('é' AS CHAR),CAST('' AS CHAR(2))">("char_defaults");
        compare.template operator()<"SELECT id,v::CHAR(3),v::CHAR(3)::TEXT FROM t ORDER BY id">("ordered_char_runtime");
        compare.template operator()<"WITH x AS (SELECT v::CHAR(3) AS c FROM t) SELECT c,count(*) FROM x GROUP BY c ORDER BY c">("ordered_char_group");
        compare.template operator()<"SELECT 'a'::CHAR(3) AS c UNION SELECT 'bb'::CHAR(3) ORDER BY c">("ordered_char_union");
        compare.template operator()<"SELECT pg_input_is_valid('a','char(4)'),pg_input_is_valid('abcd  ','char(4)'),pg_input_is_valid('abcde','char(4)'),pg_input_is_valid('abc','char')">("char_validation");
        compare.template operator()<"SELECT * FROM pg_input_error_info('abcde','char(4)')">("char_error");
        compare.template operator()<"SELECT * FROM pg_input_error_info('é','character(4)')">("char_info_padding");
        compare.template operator()<R"(SELECT x,x::TEXT FROM (VALUES ('\000'::"char"),('\101'::"char"),('\200'::"char"),('\377'::"char"),('\777'::"char"),('\xyz'::"char"),('é'::"char"),(''::"char"),(NULL::"char")) v(x))">("internal_char_edges");
        compare.template operator()<R"(WITH x AS (SELECT v::"char" AS c FROM t) SELECT c,count(*) FROM x GROUP BY c ORDER BY c)">("ordered_internal_char_group");
        compare.template operator()<R"(SELECT '\377'::"char">'a'::"char",'a'::"char"='abc'::"char",NULL::"char" IS NULL)">("internal_char_comparisons");
        compare.template operator()<R"(SELECT '\377'::"char"::TEXT::CHAR(6),'abc'::"char"::VARCHAR(4))">("internal_char_character_casts");
        compare.template operator()<"SELECT .5,1.,1.25e2,1.250e-2,-0.00,123456789012345678901234567890123456789.25">("decimal_literals");
        compare.template operator()<"SELECT x,x::SMALLINT,x::INTEGER,x::BIGINT FROM (VALUES(-2.5),(-1.5),(-.5),(0.0),(.5),(1.5),(2.5)) v(x)">("decimal_rounding");
        compare.template operator()<"SELECT x,x::SMALLINT,x::INTEGER,x::BIGINT FROM (VALUES(-2.5::FLOAT8),(-1.5::FLOAT8),(-.5::FLOAT8),(0.0::FLOAT8),(.5::FLOAT8),(1.5::FLOAT8),(2.5::FLOAT8)) v(x)">("float_rounding");
        compare.template operator()<"SELECT 1.0=1.00,1.0<1.01,-1.00>-1.01,.00=0.0">("decimal_comparison");
        compare.template operator()<"WITH x AS (SELECT x FROM (VALUES(1.0),(1.00),(2.00),(NULL::NUMERIC)) v(x)) SELECT x::INTEGER,count(*) FROM x GROUP BY x ORDER BY x">("ordered_decimal_group");
        compare.template operator()<"SELECT 1.5 AS x UNION SELECT 2.5 ORDER BY x">("ordered_decimal_union");
        compare.template operator()<"SELECT x FROM (VALUES('NaN'::FLOAT8),('Infinity'::FLOAT8),('-Infinity'::FLOAT8),('0'::FLOAT8)) v(x) ORDER BY x">("ordered_float_special");
        compare.template operator()<"SELECT 'NaN'::FLOAT8='NaN'::FLOAT8,'NaN'::FLOAT8>'Infinity'::FLOAT8">("float_comparison");
        compare.template operator()<"SELECT CASE WHEN true THEN 1.25 ELSE 2.50 END,COALESCE(NULL::NUMERIC,2.50),NULLIF(1.0,1.00)">("decimal_conditionals");
        compare.template operator()<"SELECT ABS(-1.50),ABS(-1.5::DOUBLE PRECISION)">("fraction_absolute");
        compare.template operator()<"SELECT (-9223372036854775808)::TEXT,32767::SMALLINT::TEXT,42::VARCHAR(1),42::CHAR(4)">("integer_text_casts");
        compare.template operator()<"SELECT CAST('  +1.50  ' AS NUMERIC),CAST('  +1.50  ' AS DOUBLE PRECISION)">("fraction_text_input");
        compare.template operator()<"SELECT pg_input_is_valid('','int2vector'),pg_input_is_valid(' 1 3  5 ','int2vector'),pg_input_is_valid('+1 -2','int2vector'),pg_input_is_valid('1,2','int2vector'),pg_input_is_valid('1\t2','int2vector'),pg_input_is_valid('0x10','int2vector'),pg_input_is_valid('50000','int2vector')">("int2vector_input");
        compare.template operator()<"SELECT id,pg_input_is_valid(v,'int2vector') FROM t ORDER BY id">("ordered_runtime_int2vector");
        return 0;
    }
    char directory[]="/dev/shm/ctdb-input-validation-XXXXXX";require(::mkdtemp(directory));
    auto const path=std::string(directory)+"/numbers.wal";
    allocation_probe::scope allocations;
    require(ctdb::sql::detail::validate_input(" 1 3  5 ",ctdb::sql::detail::data_type::int2vector));
    require(!ctdb::sql::detail::validate_input("1\t2",ctdb::sql::detail::data_type::int2vector));
    require(!ctdb::sql::detail::validate_input("50000",ctdb::sql::detail::data_type::int2vector));
    using Parameter=Q<"SELECT pg_input_is_valid($1,'bool') AS ok,booleq($2,true) AS equal">;
    std::array<Parameter::workspace_type,4> work;
    require(Parameter{}.execute(db.view(),{.p1="junk",.p2=true},[](auto row){require(row.ok==false && row.equal==true);},work));
    run<Q<"SELECT id FROM t WHERE booleq(b,true)">>(db,[](auto row){require(row.id==1 || row.id==4);});
    run<Q<"SELECT id FROM t WHERE pg_input_is_valid(v,'bool')">>(db,[](auto row){require(row.id<=2);});
    using Bad=Q<"SELECT booleq('junk',true)">;std::array<Bad::workspace_type,4> bad;
    auto const failed=Bad{}.execute(db.view(),[](auto){require(false);},bad);
    require(!failed && failed.error()==ctdb::error::invalid_text_representation);
    run<Q<"SELECT * FROM pg_input_error_info('junk','bool')">>(db,[](auto row){require(row.message=="invalid input syntax for type boolean: \"junk\"");require(row.sql_error_code=="22P02");});
    using Numbers=ctdb::sql::create_table<"CREATE TEMPORARY TABLE numbers(id INTEGER PRIMARY KEY,v VARCHAR(20),c CHAR(3))",32>;
    static_assert(Numbers::definition.temporary);
    static_assert(!T::definition.temporary);
    using NC=ctdb::sql::catalog<Numbers>;
    ctdb::transactional_database<NC,4096,4> numbers;require(numbers.create(path));
    auto edit=[&]<ctdb::sql::fixed_string SQL>() {
        using S=ctdb::sql::statement<SQL,NC>;typename S::template workspace<4> scratch;
        return S{}.execute(numbers,{},scratch,[](auto){});
    };
    require(edit.template operator()<"INSERT INTO numbers VALUES(1,-9223372036854775808,-12)">());
    require(edit.template operator()<"UPDATE numbers SET v=9223372036854775807,c=42 WHERE id=1">());
    auto const too_long=edit.template operator()<"UPDATE numbers SET c=1234 WHERE id=1">();
    require(!too_long && too_long.error().record==ctdb::error::text_too_long);
    run<ctdb::sql::query<"SELECT v,c FROM numbers",NC>>(numbers,[](auto row){require(row.v=="9223372036854775807" && row.c=="42");});
    run<Q<"SELECT id,v::CHAR(3) AS c FROM t ORDER BY id">>(db,[](auto row){
        if(row.id==1) {auto copy=row;require(copy.c->raw()=="tru");}
        if(row.id==5)require(row.c->raw()=="   ");
    });
    using Rounded=Q<"SELECT $1::NUMERIC::INTEGER AS n,$2::DOUBLE PRECISION::INTEGER AS f">;
    std::array<Rounded::workspace_type,4> rounded;
    require(Rounded{}.execute(db.view(),{.p1=ctdb::decimal_value::parse("2.5").value(),.p2=ctdb::floating_value(2.5)},[](auto row){require(row.n==3 && row.f==2);},rounded));
    run<Q<"SELECT (-9223372036854775808)::TEXT AS v">>(db,[](auto row){auto copied=row;require(copied.v=="-9223372036854775808");});
    using D=ctdb::decimal_value;using F=ctdb::floating_value;
    require(D::parse("1.0").value()==D::parse("1.00").value());
    require(D::parse("-1.0").value()>D::parse("-1.01").value());
    require(D::parse("2147483647.49")->rounded<std::int32_t>().value()==2147483647);
    require(!D::parse("2147483647.5")->rounded<std::int32_t>());
    require(D::parse("-2147483648.49")->rounded<std::int32_t>().value()==-2147483647-1);
    require(!D::parse("-2147483648.5")->rounded<std::int32_t>());
    require(F(2.5).rounded<int>().value()==2 && F(-2.5).rounded<int>().value()==-2);
    require(!F::parse("9223372036854775808")->rounded<std::int64_t>());
    require(F::parse("-9223372036854775808")->rounded<std::int64_t>().value()==std::numeric_limits<std::int64_t>::min());
    require(!F::parse("NaN")->rounded<int>() && !F::parse("nan(payload)") && !F::parse("+-1"));
    require(!D::parse("1..2") && !D::parse("1e") && !D::parse("1e145") && !D::parse("1e+-1"));
    require(D::parse("0e144").value()==D{});
    using BadFraction=Q<"SELECT '2147483647.5'::NUMERIC::INTEGER">;
    std::array<BadFraction::workspace_type,4> bad_fraction;
    auto const range_error=BadFraction{}.execute(db.view(),[](auto){require(false);},bad_fraction);
    require(!range_error && range_error.error()==ctdb::error::numeric_overflow);
    auto rejects=[&]<ctdb::sql::fixed_string SQL>(ctdb::error expected) {
        using ErrorQuery=Q<SQL>;std::array<typename ErrorQuery::workspace_type,4> scratch;
        auto const result=ErrorQuery{}.execute(db.view(),[](auto){require(false);},scratch);
        require(!result && result.error()==expected);
    };
    rejects.template operator()<"SELECT 'not numeric'::NUMERIC">(ctdb::error::invalid_text_representation);
    rejects.template operator()<"SELECT 'nan(payload)'::DOUBLE PRECISION">(ctdb::error::invalid_text_representation);
    rejects.template operator()<"SELECT 'NaN'::DOUBLE PRECISION::INTEGER">(ctdb::error::numeric_overflow);
    rejects.template operator()<"SELECT 'Infinity'::DOUBLE PRECISION::BIGINT">(ctdb::error::numeric_overflow);
    rejects.template operator()<"SELECT '1e1000'::DOUBLE PRECISION">(ctdb::error::numeric_overflow);
    require(numbers.close());require(::unlink(path.c_str())==0);require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
