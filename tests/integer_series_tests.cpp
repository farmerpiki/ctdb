#ifndef CTDB_USE_MODULES
#include <ranges>
#include <limits>
#include <iostream>
#include <filesystem>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY, v BIGINT NOT NULL)">;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
static_assert(std::ranges::input_range<ctdb::sql::detail::integer_series_view<int>>);
static_assert(std::ranges::view<ctdb::sql::detail::integer_series_view<int>>);
static_assert([] consteval {
    unsigned count{};
    for(auto x:ctdb::sql::detail::integer_series_view(std::numeric_limits<int>::max()-1,std::numeric_limits<int>::max(),1)){(void)x;++count;}
    for(auto x:ctdb::sql::detail::integer_series_view(std::numeric_limits<int>::min()+1,std::numeric_limits<int>::min(),-1)){(void)x;++count;}
    return count==4;
}());
static_assert(!Q<"SELECT * FROM generate_series(1,10)">::needs_workspace);
static_assert(!Q<"SELECT * FROM generate_series(1,10)">::materializes_source);
static_assert(sizeof(Q<"SELECT * FROM generate_series(1,10)">::result_type)==sizeof(std::int32_t));
static_assert(sizeof(Q<"SELECT * FROM generate_series(1::bigint,10)">::result_type)==sizeof(std::int64_t));
static_assert(ctdb::sql::detail::decode_string(R"(E'a\n\x62\143\u03bb')",0,std::string_view(R"(E'a\n\x62\143\u03bb')").size())=="a\nbcλ");
int main(){
    auto const path="/dev/shm/ctdb-series-native.wal";std::filesystem::remove(path);
    {allocation_probe::scope allocations;
    ctdb::table<T::row_type,32> rows;auto const db=ctdb::sql::bind<C>(rows);
    unsigned count{};
    require(Q<"SELECT * FROM generate_series(1,1000000000) LIMIT 3">{}.execute(db,[&](auto row){require(row.generate_series==static_cast<std::int32_t>(++count));}));require(count==3);
    count=0;
    require(Q<"SELECT s FROM generate_series(5,1,-2) AS s">{}.execute(db,[&](auto row){require(row.s==5-static_cast<int>(count++)*2);}));require(count==3);
    require(Q<"SELECT * FROM generate_series(1,5,-1)">{}.execute(db,[](auto){require(false);}));
    require(Q<"SELECT * FROM generate_series(NULL::int,5)">{}.execute(db,[](auto){require(false);}));
    auto const failed=Q<"SELECT * FROM generate_series(1,5,0)">{}.execute(db,[](auto){require(false);});require(!failed && failed.error()==ctdb::error::invalid_parameter);
    using Param=Q<"SELECT x FROM generate_series($1::bigint,$2::bigint,$3::bigint) AS g(x) WHERE x>2">;
    count=0;require(Param{}.execute(db,{1,7,2},[&](auto row){require(row.x==3+2*static_cast<std::int64_t>(count++));}));require(count==3);
    using Compose=Q<"WITH s AS (SELECT x FROM generate_series(1,5) AS g(x)) SELECT SUM(x) AS total FROM s">;
    std::array<Compose::workspace_type,16> workspace;
    require(Compose{}.execute(db,[](auto row){require(row.total==15);},workspace));
    using Join=Q<"SELECT a,b FROM generate_series(1,3) AS a CROSS JOIN generate_series(1,2) AS b WHERE a=b ORDER BY a DESC">;
    std::array<Join::workspace_type,16> join_work;
    count=0;require(Join{}.execute(db,[&](auto row){require(row.a==2-static_cast<int>(count++) && row.a==row.b);},join_work));require(count==2);
    using Insert=ctdb::sql::statement<"INSERT INTO t SELECT i, i::bigint*2 FROM generate_series(1,4) AS i",C>;
    ctdb::transactional_database<C,32768,32> memory;require(memory.create(path));
    Insert::workspace<32> edit_work;require(Insert{}.execute(memory,{},edit_work,[](auto){require(false);}));require(memory.get_table<"t">().size()==4);
    require(Q<"SELECT to_char((-9223372036854775808)::bigint,'FM9999999999999999999') AS value">{}.execute(db,[](auto row){require(std::string_view(row.value)=="-9223372036854775808");}));
    require(Q<"SELECT to_char(NULL::bigint,'999') AS value, to_char(1,NULL) AS other">{}.execute(db,[](auto row){require(!row.value && !row.other);}));
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    std::filesystem::remove(path);
    std::cout<<"integer series composition, integer formatting, zero allocations: ok\n";
}
