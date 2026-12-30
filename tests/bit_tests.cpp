#ifndef CTDB_USE_MODULES
#include <filesystem>
#include <iostream>
#endif
#include <ctdb/api.hpp>
#include "upstream/support.hpp"
#include "allocation_probe.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY, b BIT(11) UNIQUE, v BIT VARYING(16), d BIT(4) DEFAULT B'0101')">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using Op=ctdb::sql::statement<SQL,C>;
static_assert(sizeof(ctdb::bit_string<11>)==4);
static_assert(!ctdb::bit_string<4>::parse("01010"));
static_assert(!ctdb::bit_string<4>::parse("010",5));
static_assert(!ctdb::bit_string<4>::parse(std::string_view("0\0",2)));
static_assert(!ctdb::bit_string<8>::parse(std::string_view("xF\0",3)));
static_assert(ctdb::bit_string<8>::parse("xAf")->length==8);
static_assert(Q<"SELECT bit_count(B'0101') AS n">::plan.scalars[1].type!=std::meta::info{});
using MatrixTable=ctdb::sql::create_table<"CREATE TABLE bit_input(v VARBIT(128) NOT NULL,o VARBIT(128) NOT NULL)">;
using MatrixCatalog=ctdb::sql::catalog<MatrixTable>;
using Matrix=ctdb::sql::query<"SELECT ~v AS inv,v & o AS a,v | o AS b,v # o AS x,v<<$1 AS sl,v>>$1 AS sr,v||o AS c,substring(v FROM $2 FOR $3) AS sub,position(o IN v) AS pos,length(v) AS len,octet_length(v) AS bytes,bit_count(v) AS ones,get_bit(v,$4) AS g,set_bit(v,$4,$5) AS edited,overlay(v PLACING o FROM $2 FOR $3) AS over FROM bit_input",MatrixCatalog>;
void matrix() {
    std::string line;
    while(std::getline(std::cin,line)) {
        std::array<std::string_view,7> fields;auto input=std::string_view(line);
        for(auto& field:fields) {auto const tab=input.find('\t');field=input.substr(0,tab);if(tab!=input.npos)input.remove_prefix(tab+1);else input={};}
        auto const v=ctdb::bit_string<128,true>::parse(fields[0]),o=ctdb::bit_string<128,true>::parse(fields[1]);require(v && o && input.empty());
        std::array<std::int32_t,5> args;
        for(std::size_t i=0;i<args.size();++i) {auto const text=fields[i+2];auto const converted=std::from_chars(text.data(),text.data()+text.size(),args[i]);require(converted.ec==std::errc{} && converted.ptr==text.data()+text.size());}
        allocation_probe::scope allocations;
        ctdb::table<MatrixTable::row_type,1> rows;require(rows.insert({*v,*o}));auto const db=ctdb::sql::bind<MatrixCatalog>(rows);
        auto const result=Matrix{}.execute(db,{args[0],args[1],args[2],args[3],args[4]},[](auto const& row){emit("result",row);});
        std::println("{}",result?"00000":sqlstate(result.error()));
        require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
}
static_assert([] consteval {
    auto const value=ctdb::bit_string<16>::parse("1111111111111111");
    auto const prefix=value->view().slice(0,3),middle=value->view().slice(3,5);
    return ctdb::detail::bit_string_value<ctdb::detail::string_function::bit_count,std::int64_t>(prefix,{},{}).value()==3 && ctdb::detail::bit_string_value<ctdb::detail::string_function::bit_count,std::int64_t>(middle,{},{}).value()==5;
}());
static_assert(ctdb::sql::detail::decode_copy_field(R"(a\t\061\x32\'\\)")=="a\t12'\\");
using DifferentWidth=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,b BIT(12) UNIQUE,v BIT VARYING(16),d BIT(4) DEFAULT B'0101')">;
static_assert(ctdb::detail::disk::schema_id<C>()!=ctdb::detail::disk::schema_id<ctdb::sql::catalog<DifferentWidth>>());
int main(int argc,char** argv){
    if(argc==2 && std::string_view(argv[1])=="--matrix"){matrix();return 0;}
    require(argc==1);
    auto const path="/dev/shm/ctdb-bit-native.wal";std::filesystem::remove(path);
    {allocation_probe::scope allocations;
    ctdb::table<T::row_type,16> rows;auto const db=ctdb::sql::bind<C>(rows);
    require(Q<"SELECT B'0101' AS a, X'AF' AS b, B'' AS empty">{}.execute(db,[](auto row){require(row.a.size()==4 && row.b.size()==8 && row.empty.size()==0);}));
    require(Q<"SELECT ~B'0101' AS n, B'0101' & B'1110' AS a, B'0101' | B'1000' AS o, B'0101' # B'1000' AS x, B'0101' >> -1 AS s">{}.execute(db,[](auto row){require(row.n[0] && !row.n[1]);require(row.a[1] && !row.a[3]);require(row.o[0]);require(row.x[0]);require(row.s[0] && row.s[2]);}));
    require(Q<"SELECT SUBSTRING(B'01010101' FROM -10 FOR 2147483646) AS b, POSITION(B'101' IN B'01010') AS p, OVERLAY(B'0101' PLACING '111' FROM 2) AS o, bit_count(B'0101') AS n, get_bit(B'0101',1) AS g, set_bit(B'0101',0,1) AS s">{}.execute(db,[](auto row){require(row.b.size()==8 && row.p==2 && row.o.size()==4 && row.n==2 && row.g==1 && row.s[0]);}));
    require(Q<"SELECT '01'::bit(4) AS a, B'0101'::bit(2) AS b, '01'::varbit AS v, B'01'||B'10' AS c">{}.execute(db,[](auto row){require(row.a.size()==4 && row.b.size()==2 && row.v.size()==2 && row.c.size()==4);}));
    require(Q<"SELECT COALESCE(NULL::bit(1),'01010101') AS b, CASE WHEN FALSE THEN B'1' ELSE '0101' END AS c, B'1'::TEXT AS t">{}.execute(db,[](auto row){require(row.b.size()==8 && row.c.size()==4 && std::string_view(row.t)=="1");}));
    require(Q<"SELECT B'1'||'0101' AS v, overlay(B'1' PLACING 'xaf' FROM 1) AS o, NULLIF(B'1','0101') AS n">{}.execute(db,[](auto row){require(row.v.size()==5 && row.o.size()==8 && row.n->size()==1);}));
    require(Q<"SELECT overlay(B'101' PLACING B'11' FROM 2 FOR -1) AS b">{}.execute(db,[](auto row){require(row.b.size()==6 && row.b.canonical());}));
    auto fail=Q<"SELECT B'01' & B'1'">{}.execute(db,[](auto){require(false);});require(!fail && fail.error()==ctdb::error::bit_length_mismatch);
    for(auto const preallocation:{0ul,65536ul}) {
    ctdb::transactional_database<C,32768,16> memory(ctdb::wal_options{.preallocate_bytes=preallocation});require(memory.create(path));
    Op<"INSERT INTO t(id,b,v) VALUES(1,B'01010101010',X'AF')">::workspace<16> work;
    require(Op<"INSERT INTO t(id,b,v) VALUES(1,B'01010101010',X'AF')">{}.execute(memory,{},work,[](auto){require(false);}));
    require(memory.get_table<"t">().size()==1);
    using Update=Op<"UPDATE t SET b = ~b,v=substring(v FROM 2) WHERE id=1 RETURNING b,v">;
    Update::workspace<16> edit;require(Update{}.execute(memory,{},edit,[](auto row){require(row.b->size()==11 && row.v->size()==7);}));
    unsigned seen{};
    using Lookup=Q<"SELECT id FROM t WHERE b=B'10101010101'">;
    static_assert(Lookup::uses_unique_key_lookup);
    require(Lookup{}.execute(memory.view(),[&](auto row){++seen;require(row.id==1);}));require(seen==1);
    require(Q<"SELECT id FROM t WHERE b='10101010101010'">{}.execute(memory.view(),[](auto){require(false);}));
    using Derived=Q<"WITH shortened AS (SELECT substring(v FROM 2) AS bits FROM t) SELECT bit_count(bits) AS ones,length(bits) AS len FROM shortened">;
    std::array<Derived::workspace_type,16> derived;require(Derived{}.execute(memory.view(),[](auto row){require(row.ones==5 && row.len==6);},derived));
    using Failed=Op<"INSERT INTO t(id,b,v) VALUES(2,B'11111111111',B'01'),(3,B'1',B'01')">;
    Failed::workspace<16> failed;auto const rejected=Failed{}.execute(memory,{},failed,[](auto){require(false);});require(!rejected && rejected.error().record==ctdb::error::bit_length_mismatch && memory.get_table<"t">().size()==1);
    require(memory.compact());require(memory.close());require(memory.open(path));
    require(Q<"SELECT length(b) AS n, bit_count(v) AS ones, d FROM t">{}.execute(memory.view(),[](auto row){require(row.n==11 && row.ones==5 && row.d->size()==4);}));
    require(memory.close());require(::unlink(path)==0);
    }
    ctdb::persistent_database<C,16> snapshot,restored;
    require(snapshot.insert<"t">({1,*ctdb::bit_string<11>::parse("10101010101"),*ctdb::bit_string<16,true>::parse("0101111"),*ctdb::bit_string<4>::parse("0101")}));
    require(snapshot.checkpoint("/dev/shm/ctdb-bit-native.snapshot"));require(restored.restore("/dev/shm/ctdb-bit-native.snapshot"));
    require(restored.get_table<"t">().with_key(1,[](auto row){require(row.v->size()==7 && row.v->canonical());}));require(::unlink("/dev/shm/ctdb-bit-native.snapshot")==0);
    // Reject malformed wire lengths and nonzero unused tail bits.
    std::array<unsigned char,5> wire{3,0,0,0,0xe1};
    ctdb::detail::disk::byte_reader bad(wire);ctdb::bit_string<8,true> value;
    require(!ctdb::detail::disk::read_value<ctdb::bit_string<8,true>>(bad,value));
    wire[0]=9;ctdb::detail::disk::byte_reader too_wide(wire);require(!ctdb::detail::disk::read_value<ctdb::bit_string<8,true>>(too_wide,value));wire[0]=3;
    wire[4]=0xe0;ctdb::detail::disk::byte_reader good(wire);require(ctdb::detail::disk::read_value<ctdb::bit_string<8,true>>(good,value) && value.size()==3);
    ctdb::transactional_database<MatrixCatalog,32768,2> wide;
    require(wide.create(path));require(wide.begin());require(wide.insert<"bit_input">({*ctdb::bit_string<128,true>::parse(""),*ctdb::bit_string<128,true>::parse("1")}));require(wide.commit());require(wide.close());require(wide.open(path));require(wide.get_table<"bit_input">().size()==1);require(wide.close());require(::unlink(path)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    std::filesystem::remove(path);std::cout<<"packed BIT/VARBIT kernels, SQL composition, persistence, zero allocations: ok\n";
}
