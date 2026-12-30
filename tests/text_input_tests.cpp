#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"text input line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,input TEXT,n BIGINT,c CHAR(8))",64>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Query,class DB,class F>auto run(DB& db,F out,typename Query::parameters params={}) {
    std::array<typename Query::workspace_type,16> work;
    return Query{}.execute(db.view(),params,out,work);
}
using Parsed=Q<"SELECT input::bigint AS v FROM t">;
static_assert(Parsed::requires_checked_execution);
static_assert(std::same_as<decltype(Parsed::result_type::v),std::optional<std::int64_t>>);
static_assert(ctdb::detail::integer_input<std::int64_t>("-0x8000_0000_0000_0000")==std::numeric_limits<std::int64_t>::min());
static_assert(ctdb::detail::boolean_input("  OfF\t")==false);
static_assert(ctdb::detail::integer_input<std::int16_t>("+0b_101")==5);
static_assert(!ctdb::detail::boolean_input("o"));
int main() {
    ctdb::database<C,16> db;
    CHECK(db.insert<"t">({1,"42",0,"42"}));CHECK(db.insert<"t">({2,"-7",0,"-7"}));CHECK(db.insert<"t">({3,{},0,{}}));
    char directory[]="/dev/shm/ctdb-text-input-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {
        allocation_probe::scope allocations;
        std::size_t count{};
        CHECK(run<Parsed>(db,[&](auto row){if(row.v)CHECK(row.v==42 || row.v==-7);++count;}));CHECK(count==3);
        CHECK(run<Q<"SELECT c::integer AS v FROM t WHERE id=1">>(db,[](auto row){CHECK(row.v==42);}));
        CHECK(run<Q<"SELECT SUM(input::integer)+int8 '1' AS v FROM t">>(db,[](auto row){CHECK(row.v==36);}));
        CHECK(run<Q<"SELECT input::integer AS v FROM t GROUP BY input::integer HAVING SUM(input::integer)>0 ORDER BY input::integer">>(db,[](auto row){CHECK(row.v==42);}));
        CHECK(run<Q<"SELECT input::boolean AS v FROM t WHERE FALSE">>(db,[](auto){CHECK(false);}));
        CHECK(run<Q<"SELECT CASE WHEN id=1 THEN input::integer ELSE NULL END AS v FROM t">>(db,[](auto row){if(row.v)CHECK(row.v==42);}));
        using Param=Q<"SELECT $1::integer AS v FROM t WHERE input=$1">;
        static_assert(std::same_as<decltype(Param::parameters::p1),std::optional<std::string_view>>);
        CHECK(run<Param>(db,[](auto row){CHECK(row.v==42);},{.p1="42"}));
        CHECK(run<Q<"SELECT a.id FROM t a JOIN t b ON a.input::integer=b.input::integer WHERE a.id=1">>(db,[](auto row){CHECK(row.id==1);}));
        CHECK(run<Q<"SELECT COALESCE(NULL::boolean,bool 'yes') AS v FROM t">>(db,[](auto row){CHECK(row.v);}));
        for(auto text:{""," ","+","- 1","1 2","1.0","0x","0b2","0o8","0x__1","_1","1_","1__2"}) {
            auto const value=ctdb::detail::integer_input<std::int32_t>(text);
            CHECK(!value && value.error()==ctdb::error::invalid_text_representation);
        }
        for(auto text:{"32768","-32769","0x8000","-0x8001"}) {
            auto const value=ctdb::detail::integer_input<std::int16_t>(text);
            CHECK(!value && value.error()==ctdb::error::numeric_overflow);
        }
        CHECK(!ctdb::detail::integer_input<std::int32_t>(std::string_view("1\0",2)));
        CHECK(ctdb::detail::integer_input<std::int32_t>("\t+000_123\r\n")==123);
        // Cached literal inputs must keep checked error/no-publication behavior
        // for all three fractional representations, including repeated execution.
        auto invalid_fraction=[&](auto query) {
            for(int repeat=0;repeat<2;++repeat) {
                auto const result=query.execute(db.view(),[](auto const&){CHECK(false);});
                CHECK(!result && result.error()==ctdb::error::invalid_text_representation);
            }
        };
        invalid_fraction(Q<"SELECT id FROM t WHERE id::FLOAT8='invalid'">{});
        invalid_fraction(Q<"SELECT id FROM t WHERE id::REAL='invalid'">{});
        invalid_fraction(Q<"SELECT id FROM t WHERE id::NUMERIC='invalid'">{});
        std::int64_t total=std::numeric_limits<std::int64_t>::max();
        CHECK(!ctdb::detail::add_numeric(total,std::int64_t{1},total));
        CHECK(total==std::numeric_limits<std::int64_t>::max());
        CHECK(db.insert<"t">({4,"invalid",0,"bad"}));
        CHECK(run<Q<"SELECT CASE WHEN id<4 THEN input::integer ELSE NULL END AS v FROM t">>(db,[](auto row){if(row.v)CHECK(row.v==42 || row.v==-7);}));
        auto failed=run<Parsed>(db,[](auto){CHECK(false);});
        CHECK(!failed && failed.error()==ctdb::error::invalid_text_representation);
        ctdb::transactional_database<C,16384,16> wal;
        CHECK(wal.create(path.data()));CHECK(wal.begin());
        CHECK(wal.insert<"t">({1,"42",0,"42"}));CHECK(wal.insert<"t">({2,"bad",0,"bad"}));CHECK(wal.commit());
        using Bad=S<"UPDATE t SET n=input::bigint RETURNING id,n">;
        Bad::workspace<16> bad;
        auto result=Bad{}.execute(wal,{},bad,[](auto){CHECK(false);});
        CHECK(!result && result.error().record==ctdb::error::invalid_text_representation);
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==0);}));
        using Good=S<"WITH changed AS (UPDATE t SET n=input::bigint WHERE id=1 RETURNING input) SELECT input::integer AS v FROM changed">;
        Good::workspace<16> good;
        CHECK(Good{}.execute(wal,{},good,[](auto row){CHECK(row.v==42);}));
        using Insert=S<"INSERT INTO t(id,input,n,c) VALUES(3,'3',int8 '3','3') RETURNING input::integer AS v">;
        Insert::workspace<16> inserted;
        CHECK(Insert{}.execute(wal,{},inserted,[](auto row){CHECK(row.v==3);}));
        CHECK(wal.compact());CHECK(wal.close());CHECK(wal.open(path.data()));
        CHECK(wal.get_table<"t">().with_key(1,[](auto row){CHECK(row.n==42);}));CHECK(wal.close());
        CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
