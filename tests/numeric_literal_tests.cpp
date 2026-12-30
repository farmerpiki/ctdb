#ifndef CTDB_USE_MODULES
#include <filesystem>
#endif
#include <ctdb/api.hpp>
#include "upstream/support.hpp"
#include "allocation_probe.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE literals(id INTEGER PRIMARY KEY,n NUMERIC NOT NULL,f FLOAT8 NOT NULL)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using Op=ctdb::sql::statement<SQL,C>;
using Small=Q<"SELECT -0x8000_0000 AS v">;
using Large=Q<"SELECT 0x8000_0000 AS v">;
using Minimum=Q<"SELECT -0x8000_0000_0000_0000 AS v">;
using Wide=Q<"SELECT 0x8000_0000_0000_0000 AS v">;
static_assert(std::same_as<decltype(Small::result_type{}.v),std::int32_t>);
static_assert(std::same_as<decltype(Large::result_type{}.v),std::int64_t>);
static_assert(std::same_as<decltype(Minimum::result_type{}.v),std::int64_t>);
static_assert(std::same_as<decltype(Wide::result_type{}.v),ctdb::decimal_value>);
static_assert(ctdb::sql::detail::literal_number_text(" - /* whitespace */ 0b_10_0101")=="-37");
static_assert(ctdb::sql::detail::literal_number_text("0x1_00000000_00000000_00000000_00000000_00000000")=="1461501637330902918203684832716283019655932542976");
int main(){
    using ctdb::sql::detail::lexer;
    for(auto invalid:{"0b","0b__1","0b2","0o8","0xG","0x1.2","1__0","1_","1_.0","1._0",".1_","1e_2","1e+_2","$1a","$0_1"}) {
        bool failed=false;
        try {lexer tokens(invalid);auto first=tokens.next();failed=first.kind==ctdb::sql::detail::token_kind::end || tokens.next().kind!=ctdb::sql::detail::token_kind::end;}
        catch(char const*){failed=true;}
        require(failed);
    }
    auto const path="/dev/shm/ctdb-numeric-literal.wal";std::filesystem::remove(path);
    allocation_probe::scope allocations;
    ctdb::table<T::row_type,8> rows;auto const db=ctdb::sql::bind<C>(rows);
    require(Q<"SELECT 0x1_e + 0o7 - 0b1 AS v">{}.execute(db,[](auto const& row){require(row.v==36);}));
    require(Q<"SELECT 1_000.000_005 AS n,1_000.5e0_1::float8 AS f,.0_005::float4 AS r">{}.execute(db,[](auto const& row){require(row.n==*ctdb::decimal_value::parse("1000.000005"));require(row.f.value==10005 && row.r.value==0.0005f);}));
    require(Q<"SELECT 0x1_00000000_00000000_00000000_00000000_00000000 AS v">{}.execute(db,[](auto const& row){require(row.v==*ctdb::decimal_value::parse("1461501637330902918203684832716283019655932542976"));}));
    require(Q<"SELECT 1::REAL = 1.00000001 AS p,1.00000001 = 1::REAL AS q,1::REAL = 1.00000001::FLOAT8 AS d,1::REAL = 1.00000001::REAL AS r,1::REAL IS DISTINCT FROM 1.00000001 AS changed">{}.execute(db,[](auto const& row){require(row.p==false && row.q==false && row.d==false && row.r==true && row.changed==true);}));
    require(Q<"WITH s(v) AS (SELECT -0x8000000000000001) SELECT v+0b1 AS n FROM s">{}.execute(db,[](auto const& row){require(row.n==*ctdb::decimal_value::parse("-9223372036854775808"));}));
    auto const invalid_float=Q<"SELECT '1_000'::float8 AS f">{}.execute(db,[](auto const&){require(false);});
    require(!invalid_float && invalid_float.error()==ctdb::error::invalid_text_representation);
    for(auto const preallocation:{0ul,65536ul}) {
        ctdb::transactional_database<C,32768,8> persistent(ctdb::wal_options{.preallocate_bytes=preallocation});require(persistent.create(path));
        using Insert=Op<"INSERT INTO literals VALUES(0x1,0x1_00000000_00000000_00000000_00000000_00000000,1_000.000_005)">;
        Insert::workspace<8> work;require(Insert{}.execute(persistent,{},work,[](auto const&){require(false);}));
        using Update=Op<"UPDATE literals SET n=n+0b1,f=f+.0_001 WHERE id=0x1 RETURNING n,f">;
        Update::workspace<8> edits;std::size_t returned{};
        require(Update{}.execute(persistent,{},edits,[&](auto const& row){++returned;require(row.n==*ctdb::decimal_value::parse("1461501637330902918203684832716283019655932542977"));}));require(returned==1);
        require(Q<"SELECT n FROM literals WHERE f>1_000.000_005">{}.execute(persistent.view(),[](auto const& row){require(row.n==*ctdb::decimal_value::parse("1461501637330902918203684832716283019655932542977"));}));
        require(persistent.compact());require(persistent.close());
        ctdb::transactional_database<C,32768,8> reopened;require(reopened.open(path));
        require(reopened.get_table<"literals">().with_key(1,[](auto const& row){require(row.n==*ctdb::decimal_value::parse("1461501637330902918203684832716283019655932542977"));require(row.f.value>1000.000005);}));
        require(reopened.close());require(::unlink(path)==0);
    }
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
