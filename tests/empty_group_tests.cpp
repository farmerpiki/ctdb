#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"empty group line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,tag TEXT)",16>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using NoScan=Q<"SELECT 1 AS v FROM t WHERE 1/id=1 HAVING 1<2">;
static_assert(!NoScan::reads_input_rows && !NoScan::needs_workspace);
static_assert(!Q<"SELECT 1 AS v FROM t GROUP BY ()">::reads_input_rows);
static_assert(Q<"SELECT count(*) AS v FROM t GROUP BY ()">::reads_input_rows);
static_assert(Q<"SELECT 1 AS v FROM t GROUP BY () HAVING count(*)>0">::reads_input_rows);
static_assert(Q<"SELECT 1 AS v FROM t GROUP BY () ORDER BY count(*)">::reads_input_rows);
static_assert(Q<"SELECT n FROM t GROUP BY (),n">::reads_input_rows);
template<class Table>struct CountedScan {
    using row_type=typename Table::row_type;
    Table const& table;
    mutable std::size_t scans{},rows{},guards{};
    template<class F>bool for_each_while(F&& action) const {
        ++scans;return table.for_each_while([&](auto const& row){++rows;return std::invoke(action,row);});
    }
    template<class F>void read_scope(F&& action) const {++guards;table.read_scope(std::forward<F>(action));}
};
void seed(auto& db) {
    CHECK(db.template insert<"t">({0,0,"a"}));CHECK(db.template insert<"t">({1,1,"b"}));CHECK(db.template insert<"t">({2,{},"c"}));
}
int main(int argc,char** argv) {
    ctdb::database<C,8> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)std::println("{}; INSERT INTO t VALUES (0,0,'a'),(1,1,'b'),(2,NULL,'c');",T::sql_text);
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE {}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {
                using Query=Q<SQL>;std::array<typename Query::workspace_type,8> work;
                CHECK(Query{}.execute(db.view(),[](auto const& row){
                    auto const& v=ctdb::sql::get<0>(row);
                    if constexpr(ctdb::detail::nullable_type(^^std::remove_cvref_t<decltype(v)>)) {
                        if(v)std::println("{}",*v);else std::println("");
                    } else std::println("{}",v);
                },work));
            }
        };
        compare.template operator()<"SELECT 1 AS v FROM t WHERE 1/id=1 HAVING 1<2">("having_no_scan");
        compare.template operator()<"SELECT 1 AS v FROM t HAVING 1>2">("having_false");
        compare.template operator()<"SELECT 1 AS v FROM t WHERE false GROUP BY ()">("empty_singleton");
        compare.template operator()<"SELECT count(*) AS v FROM t WHERE false GROUP BY ()">("empty_count");
        compare.template operator()<"SELECT sum(n) AS v FROM t WHERE false GROUP BY ()">("empty_sum");
        compare.template operator()<"SELECT count(*) AS v FROM t GROUP BY ()">("count");
        compare.template operator()<"SELECT sum(n) AS v FROM t GROUP BY ()">("sum");
        compare.template operator()<"SELECT 1 AS v FROM t GROUP BY () HAVING count(*)=3">("hidden_count");
        compare.template operator()<"SELECT 1 AS v FROM t GROUP BY () ORDER BY count(*)">("hidden_order");
        compare.template operator()<"SELECT count(DISTINCT n) AS v FROM t GROUP BY ()">("distinct_count");
        compare.template operator()<"SELECT count(DISTINCT n) AS v FROM t WHERE false GROUP BY ()">("empty_distinct_count");
        compare.template operator()<"SELECT 7 AS v GROUP BY ()">("relation_free");
        compare.template operator()<"SELECT count(*) AS v FROM t GROUP BY (),(),n ORDER BY n">("mixed_groups");
        compare.template operator()<"SELECT 7 AS v FROM t GROUP BY (),()">("repeated_empty");
        compare.template operator()<"SELECT DISTINCT 1 AS v FROM t WHERE false GROUP BY ()">("distinct_singleton");
        compare.template operator()<"SELECT 1 AS v FROM t GROUP BY () OFFSET 1 ROWS">("offset");
        compare.template operator()<"SELECT 1 AS v FROM t GROUP BY () FETCH FIRST 0 ROWS ONLY">("limit_zero");
        compare.template operator()<"SELECT 1 AS v FROM t GROUP BY () HAVING NULL::boolean">("null_having");
        compare.template operator()<"SELECT 1 AS v FROM t a JOIN t b ON 1/a.id=b.id GROUP BY ()">("join_no_scan");
        return 0;
    }
    allocation_probe::scope allocations;
    CountedScan scan{db.get_table<"t">()};auto view=ctdb::sql::bind<C>(scan);
    unsigned count{};
    CHECK(NoScan{}.execute(view,[&](auto row){CHECK(row.v==1);++count;}));CHECK(count==1 && scan.scans==0 && scan.guards==0);
    using Pattern=Q<"SELECT 1 AS v FROM t WHERE tag LIKE $1 GROUP BY ()">;
    CHECK(Pattern{}.execute(view,{.p1=std::string_view("\\")},[](auto row){CHECK(row.v==1);}));CHECK(scan.scans==0);
    using Failure=Q<"SELECT 1/$1 AS v FROM t GROUP BY ()">;
    auto failure=Failure{}.execute(view,{.p1=0},[](auto){CHECK(false);});
    CHECK(!failure && failure.error()==ctdb::error::division_by_zero);
    using Count=Q<"SELECT count(*) AS v FROM t GROUP BY ()">;
    CHECK(Count{}.execute(view,[](auto row){CHECK(row.v==3);}));CHECK(scan.rows==3 && scan.scans==1);
    auto actual_error=Q<"SELECT count(*) FROM t WHERE 1/id=1 GROUP BY ()">{}.execute(view,[](auto){CHECK(false);});
    CHECK(!actual_error && actual_error.error()==ctdb::error::division_by_zero);
    using Page=Q<"SELECT 1 AS v FROM t GROUP BY () OFFSET $1 ROWS">;
    auto bad_offset=Page{}.execute(view,{.p1=-1},[](auto){CHECK(false);});CHECK(!bad_offset && bad_offset.error()==ctdb::error::invalid_pagination);
    char directory[]="/dev/shm/ctdb-empty-group-XXXXXX";CHECK(::mkdtemp(directory));
    std::array<char,256> path;CHECK(ctdb::detail::disk::c_string(path,{directory,"/data"}));
    for(auto const preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,8> wal(ctdb::wal_options{.preallocate_bytes=preallocate});
        CHECK(wal.create(path.data()));CHECK(wal.begin());seed(wal);CHECK(wal.commit());
        using Insert=ctdb::sql::statement<"WITH g AS (SELECT count(*) AS n FROM t GROUP BY ()) INSERT INTO t(id,n,tag) SELECT 3,n::integer,'x' FROM g RETURNING n",C>;
        Insert::workspace<8> work;count=0;
        CHECK(Insert{}.execute(wal,{},work,[&](auto row){CHECK(row.n==3);++count;}));CHECK(count==1);
        CHECK(wal.close());CHECK(wal.open(path.data()));CHECK(wal.get_table<"t">().size()==4);CHECK(wal.close());CHECK(::unlink(path.data())==0);
    }
    CHECK(::rmdir(directory)==0);
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
