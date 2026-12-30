#ifndef CTDB_USE_MODULES
#include <iostream>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,o OID UNIQUE,m MACADDR UNIQUE,w MACADDR8,s TEXT)",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert(sizeof(ctdb::oid_value)==4 && sizeof(ctdb::macaddr_value)==6 && sizeof(ctdb::macaddr8_value)==8);
static_assert(ctdb::oid_value::parse("-1")->value==4294967295U);
static_assert(ctdb::detail::fixed_scalar_cast<ctdb::oid_value>(std::int32_t{-1})->value==4294967295U);
static_assert(!ctdb::detail::fixed_scalar_cast<ctdb::oid_value>(std::int64_t{-1}));
static_assert(ctdb::detail::fixed_scalar_cast<std::int32_t>(ctdb::oid_value{4294967295U})==-1);
static_assert(ctdb::detail::fixed_scalar_cast<std::int64_t>(ctdb::oid_value{4294967295U})==4294967295LL);
static_assert(ctdb::oid_value::parse("077")->value==63 && ctdb::oid_value::parse("0xFF")->value==255);
static_assert(ctdb::oid_value::parse("0b10")->value==2);
static_assert(!ctdb::oid_value::parse("1_0") && !ctdb::oid_value::parse("4294967296"));
static_assert(ctdb::macaddr_value::parse("08:00:2b:01:02:03")==ctdb::macaddr_value::parse("0800.2b01.0203"));
static_assert(ctdb::widen_mac(*ctdb::macaddr_value::parse("08:00:2b:01:02:03"))==*ctdb::macaddr8_value::parse("08002b010203"));
static_assert(ctdb::narrow_mac(*ctdb::macaddr8_value::parse("08:00:2b:ff:fe:01:02:03"))==ctdb::macaddr_value::parse("08002b010203"));
static_assert(!ctdb::narrow_mac(*ctdb::macaddr8_value::parse("08:00:2b:01:02:03:04:05")));
static_assert(ctdb::sql::detail::validate_oidvector("01 0xFF -1\t2+3").result);
static_assert(ctdb::sql::detail::validate_oidvector("01 01XYZ").failed_element=="XYZ");
static_assert(ctdb::detail::disk::type_code<ctdb::oid_value>()!=ctdb::detail::disk::type_code<std::uint32_t>());
static_assert(ctdb::detail::disk::type_code<ctdb::macaddr_value>()!=ctdb::detail::disk::type_code<ctdb::macaddr8_value>());
static_assert(!Q<"SELECT id FROM t WHERE m='08002b010203'">::plan.checked_expressions);
static_assert(!Q<"SELECT m::MACADDR8 FROM t">::plan.checked_expressions);
static_assert(!Q<"SELECT o::BIGINT FROM t">::plan.checked_expressions);
static_assert(Q<"SELECT id FROM t WHERE m='bad'">::plan.checked_expressions);
using Text=Q<"SELECT m::TEXT AS v,w::VARCHAR(4) AS w,o::CHAR(12) AS o FROM t">;
static_assert(ctdb::detail::owned_text_type(^^decltype(Text::result_type::v)));
using Updated=Q<"SELECT id FROM t WHERE m='f7:ff:d4:fe:fd:fc'">;
static_assert(Updated::uses_unique_key_lookup);
void verify_updated(auto const& view) {
    unsigned rows{};
    require(Updated{}.execute(view,[&](auto const& row){++rows;require(row.id==1);}));require(rows==1);
    require(Q<"SELECT id FROM t WHERE m='08002b010203'">{}.execute(view,[](auto const&){require(false);}));
}
void exercise(auto& db) {
    using Insert=ctdb::sql::statement<"INSERT INTO t VALUES(1,'-1','08:00:2b:01:02:03','08:00:2b:01:02:03','0xFF'),(2,NULL,NULL,NULL,'bad')",C>;
    Insert::workspace<8> insert;require(Insert{}.execute(db,{},insert,[](auto){}));
    using Duplicate=ctdb::sql::statement<"INSERT INTO t VALUES(3,'1','08002b010203',NULL,'1')",C>;
    Duplicate::workspace<8> duplicate;
    auto const rejected=Duplicate{}.execute(db,{},duplicate,[](auto){});
    require(!rejected && rejected.error().record==ctdb::error::duplicate_key && db.template get_table<"t">().size()==2);
    unsigned rows{};
    require(Q<"SELECT (-1)::INTEGER::OID AS i,(-1)::SMALLINT::OID AS s,'4294967295'::OID::INTEGER AS n,4294967295::BIGINT::OID AS b">{}.execute(db.view(),[](auto const& row){require(row.i.value==4294967295U && row.s.value==4294967295U && row.n==-1 && row.b.value==4294967295U);}));
    auto const bad_cast=Q<"SELECT (-1)::BIGINT::OID">{}.execute(db.view(),[](auto const&){});
    require(!bad_cast && bad_cast.error()==ctdb::error::numeric_overflow);
    using Extrema=Q<"SELECT min(o) AS o,max(m) AS m,min(w) AS w,count(DISTINCT m) AS n FROM t">;
    std::array<Extrema::workspace_type,8> extrema;
    require(Extrema{}.execute(db.view(),[](auto const& row){require(row.o->value==4294967295U && row.m==ctdb::macaddr_value::parse("08002b010203") && row.w==ctdb::macaddr8_value::parse("08002b010203") && row.n==1);},extrema));
    require(Q<"WITH x AS (SELECT id,m,w,o FROM t) SELECT m::TEXT AS m,w::MACADDR AS n,o::BIGINT AS o FROM x WHERE id=1">{}.execute(db.view(),[&](auto const& row){
        ++rows;require(std::string_view(*row.m)=="08:00:2b:01:02:03" && row.n==ctdb::macaddr_value::parse("08002b010203") && row.o==4294967295LL);
    }));require(rows==1);
    std::array<Text::workspace_type,8> work;rows=0;
    require(Text{}.execute(db.view(),[&](auto const& row){
        ++rows;if(row.v)require(std::string_view(*row.v)=="08:00:2b:01:02:03" && row.w->raw()=="08:0" && row.o->raw()=="4294967295  ");
    },work));require(rows==2);
    rows=0;
    auto const invalid=Q<"SELECT id FROM t WHERE m='bad'">{}.execute(db.view(),[&](auto const&){++rows;});
    require(!invalid && invalid.error()==ctdb::error::invalid_text_representation && rows==0);
    using Update=ctdb::sql::statement<"UPDATE t SET m = ~m,w=macaddr8_set7bit(w),o=s::OID WHERE id=1 RETURNING m,w,o",C>;
    Update::workspace<8> update;
    require(Update{}.execute(db,{},update,[&](auto const& row){++rows;require(row.o->value==255 && row.m==ctdb::macaddr_value::parse("f7:ff:d4:fe:fd:fc") && row.w==ctdb::macaddr8_value::parse("0a:00:2b:ff:fe:01:02:03"));}));require(rows==1);
    verify_updated(db.view());
    using Failed=ctdb::sql::statement<"UPDATE t SET o=s::OID RETURNING id",C>;
    Failed::workspace<8> failed;rows=0;
    auto const failure=Failed{}.execute(db,{},failed,[&](auto const&){++rows;});
    require(!failure && failure.error().record==ctdb::error::invalid_text_representation && rows==0);
    require(db.template get_table<"t">().with_key(1,[](auto const& row){require(row.o->value==255);}));
    using Delete=ctdb::sql::statement<"DELETE FROM t WHERE id=2 RETURNING o,m,w",C>;
    Delete::workspace<8> deletion;
    require(Delete{}.execute(db,{},deletion,[&](auto const& row){++rows;require(!row.o && !row.m && !row.w);}));require(rows==1);
}

void input_matrix() {
    std::string line;
    while(std::getline(std::cin,line)) {
        auto const split=line.find('\t');require(split!=line.npos);
        auto const type=std::string_view(line).substr(0,split),hex=std::string_view(line).substr(split+1);
        require(hex.size()%2==0 && hex.size()<=512);std::array<char,256> input;
        for(std::size_t at=0;at<hex.size();at+=2) {
            unsigned byte{};auto const parsed=std::from_chars(hex.data()+at,hex.data()+at+2,byte,16);
            require(parsed.ec==std::errc{} && parsed.ptr==hex.data()+at+2);input[at/2]=static_cast<char>(byte);
        }
        auto const text=std::string_view(input.data(),hex.size()/2);
        allocation_probe::scope allocations;
        auto parse=[&]<class Value>() {
            auto const result=ctdb::detail::text_input<Value>(text);
            if(!result){std::println("{}|",sqlstate(result.error()));return;}
            std::array<char,Value::text_capacity> output;
            auto const written=result->to_chars(output.data(),output.data()+output.size());require(written.ec==std::errc{});
            std::println("00000|{}",std::string_view(output.data(),written.ptr));
        };
        if(type=="oid")parse.template operator()<ctdb::oid_value>();
        else if(type=="macaddr")parse.template operator()<ctdb::macaddr_value>();
        else if(type=="macaddr8")parse.template operator()<ctdb::macaddr8_value>();
        else {require(type=="oidvector");auto const result=ctdb::sql::detail::validate_oidvector(text).result;std::println("{}|",result?"00000":sqlstate(result.error()));}
        require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--input-matrix"){input_matrix();return 0;}
    require(argc==1);

    allocation_probe::scope allocations;
    {ctdb::database<C,8> db;
        require(db.insert<"t">({1,*ctdb::oid_value::parse("1234"),*ctdb::macaddr_value::parse("08:00:2b:01:02:03"),*ctdb::macaddr8_value::parse("08:00:2b:01:02:03"),"1234"}));
        unsigned rows{};require(Q<"SELECT id FROM t WHERE o=1234 AND m='08002b010203'">{}.execute(db.view(),[&](auto const& row){++rows;require(row.id==1);}));require(rows==1);
    }
    {
        char directory[]="/dev/shm/ctdb-fixed-snapshot-XXXXXX";require(::mkdtemp(directory));
        std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.snapshot"}));
        ctdb::persistent_database<C,8> snapshot,restored;
        require(snapshot.insert<"t">({1,ctdb::oid_value{4294967295U},*ctdb::macaddr_value::parse("f7:ff:d4:fe:fd:fc"),*ctdb::macaddr8_value::parse("0a:00:2b:ff:fe:01:02:03"),"255"}));
        require(snapshot.insert<"t">({2,std::nullopt,std::nullopt,std::nullopt,"nullable"}));
        require(snapshot.checkpoint(path.data()));require(restored.restore(path.data()));
        verify_updated(restored.view());require(restored.get_table<"t">().size()==2);
        require(restored.get_table<"t">().with_key(1,[](auto const& row){require(row.o->value==4294967295U && row.w==ctdb::macaddr8_value::parse("0a:00:2b:ff:fe:01:02:03"));}));
        require(restored.get_table<"t">().with_key(2,[](auto const& row){require(!row.o && !row.m && !row.w);}));
        require(::unlink(path.data())==0);require(::rmdir(directory)==0);
    }
    for(bool preallocated:{false,true}) {
        char directory[]="/dev/shm/ctdb-fixed-scalar-XXXXXX";require(::mkdtemp(directory));
        std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
        ctdb::transactional_database<C,8192,8> db(ctdb::wal_options{.preallocate_bytes=preallocated?65536ul:0ul});
        require(db.create(path.data()));exercise(db);require(db.compact());require(db.close());require(db.open(path.data()));
        require(db.template get_table<"t">().size()==1);
        require(db.template get_table<"t">().with_key(1,[](auto const& row){require(row.o->value==255 && row.m==ctdb::macaddr_value::parse("f7:ff:d4:fe:fd:fc"));}));
        verify_updated(db.view());
        require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
    }
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
