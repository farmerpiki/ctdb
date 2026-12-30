#ifndef CTDB_USE_MODULES
#include <iostream>
#endif
#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n NAME DEFAULT 'default',m MONEY,s TEXT)",256>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
struct Small:C {static constexpr std::size_t computed_array_elements=2,computed_text_bytes=16;};
using NameCase=Q<"SELECT CASE WHEN true THEN 'x'::name ELSE 'y'::text END AS a,CASE WHEN true THEN 'x'::text ELSE 'y'::name END AS b,coalesce('x'::varchar,'y'::name) AS c">;
static_assert(postgres_oid(^^decltype(NameCase::result_type::a))==25);
static_assert(postgres_oid(^^decltype(NameCase::result_type::b))==19);
static_assert(postgres_oid(^^decltype(NameCase::result_type::c))==19);
static_assert(sizeof(ctdb::money_value)==8);
static_assert(ctdb::detail::disk::type_code<ctdb::money_value>()!=ctdb::detail::disk::type_code<ctdb::bit_string<64>>());
static_assert(ctdb::detail::disk::type_code<ctdb::name_view>()!=ctdb::detail::disk::type_code<ctdb::varchar_view>());
static_assert(ctdb::money_value::parse("-92233720368547758.08")->cents==std::numeric_limits<std::int64_t>::min());
static_assert(!ctdb::money_value::parse("92233720368547758.075"));
static_assert(ctdb::money_value::parse("($123,456.78)")->cents==-12345678);
static_assert(ctdb::detail::parse_identifier<ctdb::array_value<std::string_view,4,64>>("FOO.\"a\"\"b\"")->size()==2);
static_assert(ctdb::name_view("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxé").size()==62);

template<ctdb::sql::fixed_string SQL>void error(ctdb::database<C,8> const& db,ctdb::error expected) {
    unsigned callbacks{};auto const result=Q<SQL>{}.execute(db.view(),[&](auto const&){++callbacks;});
    require(!result && result.error()==expected && callbacks==0);
}
void exercise(auto& db) {
    using Insert=ctdb::sql::statement<"INSERT INTO t(id,m,s) VALUES(1,'1.23','foo.bAr'),(2,NULL,'\"a\"\"b\".Table')",C>;
    Insert::workspace<8> insert;require(Insert{}.execute(db,{},insert,[](auto){}));
    require(Q<"SELECT id,n,parse_ident(s)[2] AS component FROM t">{}.execute(db.view(),[](auto const& row){require(row.n=="default" && row.component==(row.id==1?"bar":"table"));}));
    require(Q<"SELECT (ARRAY[1,NULL,3])[1] AS a,(ARRAY[1,NULL,3])[2] AS b,(ARRAY[1])[0] AS c,(ARRAY[1])[2] AS d,(ARRAY[1])[NULL::int] AS e">{}.execute(db.view(),[](auto const& row){require(row.a==1 && !row.b && !row.c && !row.d && !row.e);}));
    require(Q<"SELECT parse_ident(NULL::text) AS a,parse_ident('x',NULL::bool) AS b,parse_ident('foo.bar[]',false)[2] AS c">{}.execute(db.view(),[](auto const& row){require(!row.a && !row.b && row.c=="bar");}));
    require(Q<"WITH a AS (SELECT ARRAY['name',NULL,repeat('x',70)] AS names) SELECT names::name[] AS names FROM a">{}.execute(db.view(),[](auto const& row){require(row.names.size()==3 && row.names[0]=="name" && !row.names[1] && row.names[2]->size()==63);}));
    require(Q<"SELECT (array_agg(n))[1] AS n FROM t">{}.execute(db.view(),[](auto const& row){require(row.n=="default");}));
    using NamePattern=Q<"SELECT n FROM t WHERE n ~ $1">;
    unsigned matches{};require(NamePattern{}.execute(db.view(),{"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa|default"},[&](auto const& row){++matches;require(row.n=="default");}));require(matches==2);
    using Owner=Q<"SELECT parse_ident('\"a\"\"b\".Table')[1] AS n">;
    std::optional<Owner::result_type> saved;
    require(Owner{}.execute(db.view(),[&](auto const& row){saved=row;}));
    auto const copied=*saved;saved.reset();require(copied.n=="a\"b");
    require(Q<"SELECT cashlarger(NULL::money,'1'::money) AS a,cashsmaller('1'::money,NULL::money) AS b,cash_words(NULL::money) AS c">{}.execute(db.view(),[](auto const& row){require(!row.a && !row.b && !row.c);}));
    require(Q<"SELECT (-'1.23'::money) AS a,abs('-1.23'::money) AS b,1.235::numeric::money AS c,(-1.235)::numeric::money AS d">{}.execute(db.view(),[](auto const& row){require(row.a.cents==-123 && row.b.cents==123 && row.c.cents==124 && row.d.cents==-124);}));
    using Update=ctdb::sql::statement<"WITH u AS (UPDATE t SET m=m+'1.00',n=repeat('x',70)::name WHERE id=1 RETURNING m,n) SELECT m::numeric AS amount,n FROM u",C>;
    Update::workspace<8> update;require(Update{}.execute(db,{},update,[](auto const& row){require(row.amount==ctdb::decimal_value::from_scaled(std::int64_t{223},2) && row.n->size()==63);}));
    using Bad=ctdb::sql::statement<"UPDATE t SET m='92233720368547758.07'::money+'0.01'::money RETURNING m",C>;
    Bad::workspace<8> bad;auto const failed=Bad{}.execute(db,{},bad,[](auto){require(false);});require(!failed && failed.error().record==ctdb::error::numeric_overflow);
    require(db.template get_table<"t">().with_key(1,[](auto const& row){require(row.m->cents==223 && row.n->size()==63);}));
}
void regular(ctdb::database<C,8> const& db) {
    require(NameCase{}.execute(db.view(),[](auto const& row){require(row.a=="x" && row.b=="x" && row.c=="x");}));
    require(Q<"SELECT 'x.a' ~ '[[:alpha:].]' AS a,'abc' ~ '^a' AS b,'abc' ~ 'c$' AS c,'abc' ~ '^b' AS d,'x_y%' ~ '_y%' AS e,'a' !~ 'z' AS f,NULL::text !~ 'x' AS n,'aba' ~ '^(a|b)+$' AS g">{}.execute(db.view(),[](auto const& row){require(row.a==true && row.b==true && row.c==true && row.d==false && row.e==true && row.f==true && !row.n && row.g==true);}));
    using Dynamic=Q<"SELECT 'xx123' ~ $1 AS a,'xx123' !~ $1 AS b">;
    require(Dynamic{}.execute(db.view(),{"[0-9]+$"},[](auto const& row){require(row.a==true && row.b==false);}));
    auto const failed=Dynamic{}.execute(db.view(),{"["},[](auto){require(false);});require(!failed && failed.error()==ctdb::error::invalid_regular_expression);
    require(Q<"SELECT 'a' ~ '' AS a,'%' ~ E'\\\\%' AS b,'a\\\"b' ~ E'\\\\\"' AS c">{}.execute(db.view(),[](auto const& row){require(row.a==true && row.b==true && row.c==true);}));
}
void input_matrix() {
    std::string line;
    while(std::getline(std::cin,line)) {
        auto const split=line.find('\t');require(split!=line.npos);auto const mode=std::string_view(line).substr(0,split);
        auto const remainder=std::string_view(line).substr(split+1);auto const separator=remainder.find('\t');
        auto decode=[](std::string_view hex,std::span<char> bytes) {
            require(hex.size()%2==0 && hex.size()/2<=bytes.size());
            for(std::size_t at=0;at<hex.size();at+=2){unsigned byte{};auto const parsed=std::from_chars(hex.data()+at,hex.data()+at+2,byte,16);require(parsed.ec==std::errc{} && parsed.ptr==hex.data()+at+2);bytes[at/2]=static_cast<char>(byte);}
            return std::string_view(bytes.data(),hex.size()/2);
        };
        std::array<char,4096> input,subject;
        auto const text=decode(remainder.substr(0,separator),input);
        auto const value=separator==remainder.npos?std::string_view{}:decode(remainder.substr(separator+1),subject);
        allocation_probe::scope allocations;
        if(mode=="money") {
            auto const money=ctdb::detail::text_input<ctdb::money_value>(text);
            if(!money)std::println("{}|",sqlstate(money.error()));
            else {std::array<char,ctdb::money_value::text_capacity> out;auto const written=money->to_chars(out.data(),out.data()+out.size());require(written.ec==std::errc{});std::println("00000|{}",std::string_view(out.data(),written.ptr));}
        } else if(mode=="ident") {
            auto const identifiers=ctdb::detail::parse_identifier<ctdb::array_value<std::string_view,256,4096>>(text);
            if(!identifiers)std::println("{}|",sqlstate(identifiers.error()));
            else {auto const out=ctdb::detail::scalar_text_value(*identifiers);require(out);std::print("00000|");for(unsigned char byte:std::string_view(*out))std::print("{:02x}",byte);std::println();}
        } else {
            require(mode=="regular");auto const program=ctdb::detail::compile_regular(text);
            if(!program)std::println("{}|",sqlstate(program.error()));
            else std::println("00000|{}",ctdb::detail::match_similar(value,ctdb::detail::view_similar(*program))?"true":"false");
        }
        require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--input-matrix"){input_matrix();return 0;}
    require(argc==1);
    allocation_probe::scope allocations;
    {ctdb::database<C,8> db;regular(db);
        error<"SELECT (-'-92233720368547758.08'::money)">(db,ctdb::error::numeric_overflow);
        error<"SELECT '1'::money/0.0::float8">(db,ctdb::error::division_by_zero);
        error<"SELECT '1'::money/0::money">(db,ctdb::error::division_by_zero);
        error<"SELECT 9223372036854775807::bigint::money">(db,ctdb::error::numeric_overflow);
        error<"SELECT ARRAY[E'bad\\xFF']::name[]">(db,ctdb::error::invalid_text_encoding);
        using Input=Q<"SELECT parse_ident($1) AS a">;
        char const invalid[]{char(0xff)};auto const result=Input{}.execute(db.view(),{std::string_view(invalid,1)},[](auto){require(false);});require(!result && result.error()==ctdb::error::invalid_text_encoding);
        using Limited=ctdb::sql::query<"SELECT parse_ident('a.b.c')",Small>;
        ctdb::database<Small,8> small;auto const limited=Limited{}.execute(small.view(),[](auto){require(false);});require(!limited && limited.error()==ctdb::error::workspace_exhausted);
    }
    for(bool preallocated:{false,true}) {
        char directory[]="/dev/shm/ctdb-name-money-XXXXXX";require(::mkdtemp(directory));
        std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
        ctdb::transactional_database<C,32768,8> db(ctdb::wal_options{.preallocate_bytes=preallocated?65536ul:0ul});
        require(db.create(path.data()));exercise(db);require(db.compact());require(db.close());require(db.open(path.data()));
        require(db.template get_table<"t">().with_key(1,[](auto const& row){require(row.n->size()==63 && row.m->cents==223);}));
        require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
    }
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
