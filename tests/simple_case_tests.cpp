#ifndef CTDB_USE_MODULES
#include <print>
#include <cstdlib>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#define CHECK(...) do {if(!(__VA_ARGS__)){std::println(stderr,"simple CASE line {}: {}",__LINE__,#__VA_ARGS__);std::abort();}}while(false)
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,flag BOOLEAN,label TEXT,s SMALLINT,b BIGINT)",32>;
using C=ctdb::sql::catalog<T>;
using DB=ctdb::database<C,16>;
using WAL=ctdb::transactional_database<C,8192,16>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<ctdb::sql::fixed_string SQL>using S=ctdb::sql::statement<SQL,C>;
template<class Engine>void seed(Engine& db) {
    CHECK(db.template insert<"t">({1,1,true,"alpha",1,2147483648LL}));
    CHECK(db.template insert<"t">({2,2,false,"beta",2,2}));
    CHECK(db.template insert<"t">({3,{},{},{},{},{}}));
}
template<ctdb::sql::fixed_string SQL>void compare(DB& db,bool script,char const* name) {
    std::println("{}CASE {}",script?"\\echo ":"",name);
    if(script)std::println("{};",SQL.view());
    else {
        using Query=Q<SQL>;std::array<typename Query::workspace_type,16> work;
        CHECK(Query{}.execute(db.view(),[](auto row){
            auto const& v=row.v;
            if constexpr(ctdb::detail::nullable_type(^^std::remove_cvref_t<decltype(v)>)) {
                if(v)std::println("{}",*v);else std::println("");
            } else std::println("{}",v);
        },work));
    }
}
void comparisons(DB& db,bool script) {
    if(script)std::println("{}; INSERT INTO t VALUES(1,1,true,'alpha',1,2147483648),(2,2,false,'beta',2,2),(3,NULL,NULL,NULL,NULL,NULL);",T::sql_text);
    compare<"SELECT CASE n WHEN 1 THEN 'one' WHEN 2 THEN 'two' ELSE 'other' END AS v FROM t ORDER BY id">(db,script,"ordered_numbers");
    compare<"SELECT CASE n WHEN NULL THEN 99 WHEN 1 THEN 11 END AS v FROM t ORDER BY id">(db,script,"ordered_null");
    compare<"SELECT CASE label WHEN 'alpha' THEN n WHEN 'beta' THEN n+10 ELSE 0 END AS v FROM t ORDER BY id">(db,script,"ordered_text");
    compare<"SELECT CASE flag WHEN true THEN 1 WHEN false THEN 2 ELSE 3 END AS v FROM t ORDER BY id">(db,script,"ordered_boolean");
    compare<"SELECT CASE n+1 WHEN 2 THEN 10 WHEN 3 THEN 20 END AS v FROM t ORDER BY id">(db,script,"ordered_computed_input");
    compare<"SELECT CASE n WHEN id+1 THEN 0 WHEN id THEN 7 ELSE 9 END AS v FROM t ORDER BY id">(db,script,"ordered_computed_match");
    compare<"SELECT CASE n WHEN 1 THEN CASE flag WHEN true THEN n+4 ELSE 0 END ELSE CASE WHEN n IS NULL THEN 8 ELSE 9 END END AS v FROM t ORDER BY id">(db,script,"ordered_nested");
    compare<"SELECT SUM(CASE n WHEN 1 THEN 10 WHEN 2 THEN 20 ELSE 0 END) AS v FROM t">(db,script,"aggregate_input");
    compare<"SELECT CASE SUM(n) WHEN 3 THEN COUNT(*) ELSE 0 END AS v FROM t">(db,script,"aggregate_selector");
    compare<"SELECT CASE 3 WHEN SUM(n) THEN 11 ELSE 0 END AS v FROM t">(db,script,"aggregate_match");
    compare<"SELECT COUNT(*) AS v FROM t GROUP BY CASE n WHEN 1 THEN 0 ELSE 1 END HAVING CASE COUNT(*) WHEN 2 THEN true ELSE false END ORDER BY v">(db,script,"ordered_grouped");
    compare<"SELECT a.id AS v FROM t a JOIN t b ON CASE a.n WHEN b.n THEN true ELSE false END WHERE CASE a.n WHEN 2 THEN true ELSE false END">(db,script,"join_where");
    compare<"SELECT CASE s WHEN 32768 THEN b WHEN 1 THEN 2147483648 ELSE 0 END AS v FROM t ORDER BY id">(db,script,"ordered_widths");
    compare<"SELECT CASE NULL WHEN NULL THEN 99 ELSE 7 END AS v FROM t WHERE id=1">(db,script,"unknown_selector");
    compare<"SELECT SUM(n) FILTER(WHERE CASE n WHEN 1 THEN false ELSE true END) AS v FROM t">(db,script,"aggregate_filter");
    compare<"SELECT DISTINCT CASE n WHEN 1 THEN 1 ELSE 0 END AS v FROM t ORDER BY v">(db,script,"ordered_distinct");
    compare<"SELECT GREATEST(n,10,NULL) AS v FROM t ORDER BY id">(db,script,"ordered_greatest");
    compare<"SELECT LEAST(n,10,NULL) AS v FROM t ORDER BY id">(db,script,"ordered_least");
    compare<"SELECT GREATEST(n,s,b) AS v FROM t ORDER BY id">(db,script,"ordered_extremum_widths");
    compare<"SELECT CASE GREATEST(flag,false) WHEN true THEN 1 ELSE 0 END AS v FROM t ORDER BY id">(db,script,"ordered_boolean_extremum");
    compare<"SELECT CASE true WHEN n=1 THEN 1 WHEN n>1 THEN 2 ELSE 3 END AS v FROM t ORDER BY id">(db,script,"ordered_boolean_match");
    compare<"SELECT CASE WHEN flag THEN SUM(n) ELSE 0 END AS v FROM t GROUP BY flag ORDER BY v">(db,script,"ordered_grouped_boolean");
    compare<"SELECT CASE WHEN COALESCE(flag,false) THEN SUM(n) ELSE 0 END AS v FROM t GROUP BY flag ORDER BY v">(db,script,"ordered_grouped_boolean_expression");
}
void checks(DB const& db) {
    using Plain=Q<"SELECT CASE n WHEN 1 THEN 10 ELSE 20 END AS v FROM t">;
    static_assert(!Plain::plan.checked_expressions);
    static_assert(std::same_as<decltype(Plain::result_type::v),int>);
    using Omitted=Q<"SELECT CASE n WHEN 1 THEN 10 END AS v FROM t">;
    static_assert(std::same_as<decltype(Omitted::result_type::v),std::optional<int>>);
    using Text=Q<"SELECT CASE n WHEN 1 THEN label ELSE 'fallback' END AS v FROM t">;
    static_assert(ctdb::detail::text_capacity(^^Text::result_type::v)==32);
    using TextBudget=Q<"SELECT CASE $1 WHEN label THEN 'x' ELSE 'y' END AS v FROM t">;
    static_assert(ctdb::detail::text_capacity(^^TextBudget::result_type::v)==1);
    using Params=Q<"SELECT CASE $1 WHEN s THEN 1 WHEN 32768 THEN 2 ELSE 3 END AS v FROM t WHERE id=1">;
    static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<int>>);
    CHECK(Params{}.execute(db.view(),{32768},[](auto r){CHECK(r.v==2);}));
    using Later=Q<"SELECT CASE $1 WHEN NULL THEN 99 ELSE 1 END AS v FROM t WHERE id=$1">;
    CHECK(Later{}.execute(db.view(),{1},[](auto r){CHECK(r.v==1);}));
    using Narrow=Q<"SELECT CASE COALESCE(s,$1) WHEN 32768 THEN 99 ELSE 1 END AS v FROM t WHERE id=1">;
    static_assert(std::same_as<decltype(Narrow::parameters::p1),std::optional<std::int16_t>>);
    CHECK(Narrow{}.execute(db.view(),{1},[](auto r){CHECK(r.v==1);}));
    using Lazy=Q<"SELECT CASE n WHEN 1 THEN label WHEN 1/(id-1) THEN 'bad' ELSE 'other' END AS v FROM t WHERE id=1">;
    CHECK(Lazy{}.execute(db.view(),[&](auto r){CHECK(r.v=="alpha");CHECK(db.get_table<"t">().with_key(1,[&](auto row){CHECK(r.v->data()==row.label->data());}));}));
    using ResultLazy=Q<"SELECT CASE n WHEN 2 THEN 1/(id-1) ELSE 9 END AS v FROM t WHERE id=1">;
    CHECK(ResultLazy{}.execute(db.view(),[](auto r){CHECK(r.v==9);}));
    using Numeric=Q<"SELECT CASE SUM(b) WHEN 2147483650 THEN ABS(SUM(b)) ELSE 0 END AS v FROM t">;
    CHECK(Numeric{}.execute(db.view(),[](auto r){CHECK(r.v==2147483650LL);}));
    using DifferentMatches=Q<"SELECT SUM(CASE n WHEN 1 THEN 1 ELSE 0 END)+SUM(CASE n WHEN 99 THEN 1 ELSE 0 END) AS v FROM t">;
    static_assert(DifferentMatches::plan.reduction_count==2);
    CHECK(DifferentMatches{}.execute(db.view(),[](auto r){CHECK(r.v==1);}));
    using Clamp=Q<"SELECT LEAST(GREATEST(n,0),1) AS v FROM t">;
    static_assert(std::same_as<decltype(Clamp::result_type::v),int>);
    CHECK(Clamp{}.execute(db.view(),[](auto r){CHECK(r.v==0 || r.v==1);}));
    using ExactMax=Q<"SELECT GREATEST(SUM(b),0) AS v FROM t">;
    CHECK(ExactMax{}.execute(db.view(),[](auto r){CHECK(r.v==2147483650LL);}));
    using Input=Q<"SELECT CASE 1/(id-2) WHEN 1 THEN 2 WHEN 3 THEN 4 ELSE 5 END AS v FROM t">;
    static_assert([] {std::size_t count{};for(auto const& n:std::span(Input::plan.syntax.scalars.data(),Input::plan.syntax.scalar_count))count+=n.kind==ctdb::sql::detail::scalar_kind::divide;return count==1;}());
    auto bad=Input{}.execute(db.view(),[](auto){CHECK(false);});CHECK(!bad && bad.error()==ctdb::error::division_by_zero);
    using Match=Q<"SELECT CASE n WHEN 9 THEN 1 WHEN 1/(id-2) THEN 2 ELSE 3 END AS v FROM t">;
    bad=Match{}.execute(db.view(),[](auto){CHECK(false);});CHECK(!bad && bad.error()==ctdb::error::division_by_zero);
    using NullMatch=Q<"SELECT CASE n WHEN 1/(id-3) THEN 1 ELSE 0 END AS v FROM t WHERE id=3">;
    bad=NullMatch{}.execute(db.view(),[](auto){CHECK(false);});CHECK(!bad && bad.error()==ctdb::error::division_by_zero);
    using Eager=Q<"SELECT LEAST(n,1/(id-1)) AS v FROM t WHERE id=1">;
    bad=Eager{}.execute(db.view(),[](auto){CHECK(false);});CHECK(!bad && bad.error()==ctdb::error::division_by_zero);
    using TextLazy=Q<"SELECT CASE label WHEN 'alpha' THEN 1 WHEN $1 THEN 2 ELSE 0 END AS v FROM t WHERE id=$2">;
    std::array<char,257> long_text;long_text.fill('x');
    std::string_view const value(long_text.data(),long_text.size());
    CHECK(TextLazy{}.execute(db.view(),{value,1},[](auto r){CHECK(r.v==1);}));
    bad=TextLazy{}.execute(db.view(),{value,2},[](auto){CHECK(false);});CHECK(!bad && bad.error()==ctdb::error::text_too_long);
    using Hidden=Q<"SELECT id FROM t ORDER BY CASE n WHEN 1 THEN 9 ELSE 0 END,id">;
    std::array<Hidden::workspace_type,4> work;int count{};
    CHECK(Hidden{}.execute(db.view(),[&](auto r){constexpr std::array ids{2,3,1};CHECK(r.id==ids[count++]);},work));CHECK(count==3);
}
template<class Statement>void execute(WAL& db,auto action) {
    typename Statement::template workspace<16> work;CHECK(Statement{}.execute(db,{},work,action));
}
void transactions(char const* path) {
    WAL db;CHECK(db.create(path));CHECK(db.begin());seed(db);CHECK(db.commit());
    execute<S<"UPDATE t SET n=CASE id WHEN 1 THEN GREATEST(n,7) ELSE n END RETURNING CASE id WHEN 1 THEN n ELSE 0 END AS v">>(db,[](auto r){CHECK(r.v==7 || r.v==0);} );
    execute<S<"INSERT INTO t VALUES(4,CASE 2 WHEN 2 THEN 8 END,true,'four',4,4) RETURNING n">>(db,[](auto r){CHECK(r.n==8);} );
    execute<S<"INSERT INTO t VALUES(4,9,false,'unused',4,4) ON CONFLICT(id) DO UPDATE SET n=CASE excluded.n WHEN 9 THEN 10 ELSE t.n END RETURNING n">>(db,[](auto r){CHECK(r.n==10);} );
    execute<S<"WITH changed AS(UPDATE t SET label=CASE n WHEN 10 THEN 'ten' ELSE label END WHERE id=4 RETURNING id,n,label) INSERT INTO t(id,n,label) SELECT id+1 AS id,CASE n WHEN 10 THEN 11 ELSE n END AS n,label FROM changed RETURNING n,label">>(db,[](auto r){CHECK(r.n==11 && r.label=="ten");} );
    using Bad=S<"UPDATE t SET n=99 RETURNING CASE id WHEN 1 THEN 0 ELSE 1/(id-2) END AS v">;
    Bad::workspace<16> work;auto failed=Bad{}.execute(db,{},work,[](auto){CHECK(false);});CHECK(!failed && failed.error().record==ctdb::error::division_by_zero);
    CHECK(db.get_table<"t">().with_key(1,[](auto r){CHECK(r.n==7);}));
    execute<S<"WITH removed AS(DELETE FROM t WHERE id=5 RETURNING CASE n WHEN 11 THEN label ELSE 'bad' END AS label) SELECT CASE label WHEN 'ten' THEN 1 ELSE 0 END AS v FROM removed">>(db,[](auto r){CHECK(r.v==1);} );
    CHECK(db.compact());CHECK(db.close());CHECK(db.open(path));CHECK(db.get_table<"t">().size()==4);
    CHECK(db.get_table<"t">().with_key(4,[](auto r){CHECK(r.n==10 && r.label=="ten");}));CHECK(db.close());
}
int main(int argc,char**argv) {
    DB db;seed(db);if(argc==2){comparisons(db,std::string_view(argv[1])=="--postgres-script");return 0;}
    char directory[]="/dev/shm/ctdb-case-XXXXXX";CHECK(::mkdtemp(directory));std::array<char,256> path;
    CHECK(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    {allocation_probe::scope scope;checks(db);transactions(path.data());}
    CHECK(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    CHECK(::unlink(path.data())==0);CHECK(::rmdir(directory)==0);
}
