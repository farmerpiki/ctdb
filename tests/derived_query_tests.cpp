#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,label TEXT)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Parameters=Q<"SELECT x+$2 AS v FROM (SELECT $1::integer AS x) s WHERE x>0 ORDER BY v">;
static_assert(std::same_as<decltype(Parameters::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Parameters::parameters::p2),std::optional<std::int32_t>>);
static_assert(Q<"SELECT * FROM (SELECT 1 AS x) s">::output_capacity(64)==1);
static_assert(Q<"SELECT count(*) FROM (SELECT 1 AS x LIMIT 0) s">::output_capacity(64)==1);
static_assert(!Q<"SELECT * FROM (SELECT 1 AS x) s">::needs_workspace);
int main(int argc,char** argv) {
    ctdb::database<C,8> db;
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE ordered_{}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {
                using Query=Q<SQL>;std::array<typename Query::workspace_type,8> work;
                require(Query{}.execute(db.view(),[](auto const& row){
                    bool first=true;
                    template for(constexpr auto member:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
                        if(!first)std::putchar('|');
                        first=false;
                        auto const& value=row.[:member:];
                        if(ctdb::detail::present(value)) {
                            auto const& v=ctdb::detail::unbox(value);
                            using V=std::remove_cvref_t<decltype(v)>;
                            if constexpr(std::same_as<V,ctdb::bytea_view>) {std::print("\\x");for(unsigned char byte:v.raw())std::print("{:02x}",byte);}
                            else if constexpr(std::same_as<V,bool>)std::print("{}",v?"t":"f");
                            else if constexpr(ctdb::sql::detail::numeric_type(std::meta::dealias(^^V))){std::array<char,128> buffer;auto [end,ec]=v.to_chars(buffer.data(),buffer.data()+buffer.size());require(ec==std::errc{});std::print("{}",std::string_view(buffer.data(),end));}
                            else std::print("{}",v);
                        }
                    }
                    std::putchar('\n');
                },work));
            }
        };
        compare.template operator()<R"sql(SELECT * FROM (SELECT 1) AS v(x))sql">("simple");
        compare.template operator()<R"sql(SELECT x+1 AS y FROM (SELECT x*2 AS x FROM (SELECT 3 AS x) a) b)sql">("nested");
        compare.template operator()<R"sql(SELECT a.x,b.y FROM (VALUES(1),(2)) a(x) JOIN (VALUES(2,20),(3,30)) b(x,y) USING(x))sql">("values_join");
        compare.template operator()<R"sql(SELECT a.x,b.y FROM (SELECT x FROM (VALUES(1),(2)) v(x)) a LEFT JOIN (SELECT x,y FROM (VALUES(2,20),(3,30)) v(x,y)) b USING(x) ORDER BY a.x)sql">("left");
        compare.template operator()<R"sql(SELECT a.x,b.y FROM (VALUES(1),(2)) a(x) RIGHT JOIN (VALUES(2,20),(3,30)) b(x,y) USING(x) ORDER BY b.y)sql">("right");
        compare.template operator()<R"sql(SELECT x,a.y,b.z FROM (VALUES(1,10),(2,20)) a(x,y) FULL JOIN (VALUES(2,200),(3,300)) b(x,z) USING(x) ORDER BY x)sql">("full");
        compare.template operator()<R"sql(SELECT a.x,b.y FROM (SELECT 1 AS x) a CROSS JOIN (SELECT 2 AS y) b)sql">("cross");
        compare.template operator()<R"sql(SELECT a.x,b.y FROM (SELECT 1 AS x) a, (SELECT 2 AS y) b)sql">("comma");
        compare.template operator()<R"sql(SELECT * FROM (SELECT 1 AS x,2 AS y) a NATURAL JOIN (SELECT 1 AS x,3 AS z) b)sql">("natural");
        compare.template operator()<R"sql(SELECT a.x,b.z FROM (SELECT x,y FROM (VALUES(1),(2)) v(x) JOIN (VALUES(1,10),(2,20)) w(k,y) ON x=k) a JOIN (VALUES(1,100),(2,200)) b(k,z) ON a.x=b.k ORDER BY a.x)sql">("three_sources");
        compare.template operator()<R"sql(SELECT sum(n) FROM (SELECT x,count(*) AS n FROM (VALUES(1),(1),(2)) v(x) GROUP BY x) s)sql">("aggregate");
        compare.template operator()<R"sql(SELECT x,n FROM (SELECT x,sum(y) FILTER(WHERE y>1) AS n FROM (VALUES(1,1),(1,2),(2,3)) v(x,y) GROUP BY x HAVING sum(y)>2) s ORDER BY x)sql">("group_filter");
        compare.template operator()<R"sql(SELECT count(*) FROM (SELECT DISTINCT x FROM (VALUES(1),(1),(2)) v(x)) s)sql">("distinct");
        compare.template operator()<R"sql(SELECT n FROM (SELECT count(DISTINCT x) AS n FROM (VALUES(1),(1),(2)) v(x)) s)sql">("distinct_aggregate");
        compare.template operator()<R"sql(SELECT x FROM (SELECT x FROM (VALUES(3),(1),(2)) v(x) ORDER BY x DESC FETCH FIRST 2 ROWS ONLY) s ORDER BY x)sql">("ordering");
        compare.template operator()<R"sql(SELECT column1 FROM (VALUES(3),(1),(2) ORDER BY column1 FETCH FIRST 2 ROWS ONLY) s ORDER BY column1)sql">("values_order");
        compare.template operator()<R"sql(SELECT x FROM (SELECT x FROM (VALUES(1),(1),(2)) v(x) ORDER BY x FETCH FIRST 1 ROW WITH TIES) s)sql">("ties");
        compare.template operator()<R"sql(SELECT x FROM (SELECT x FROM (VALUES(1),(2),(3)) v(x) ORDER BY x) s OFFSET 1 ROW FETCH FIRST 1 ROW ONLY)sql">("outer_offset");
        compare.template operator()<R"sql(SELECT x IS NULL FROM (SELECT NULL::integer AS x) s)sql">("nulls");
        compare.template operator()<R"sql(SELECT count(*) FROM (SELECT 1 AS x WHERE false) s)sql">("empty");
        compare.template operator()<R"sql(SELECT n FROM (SELECT count(*) AS n FROM (VALUES(1)) v(x) WHERE false) s)sql">("empty_group");
        compare.template operator()<R"sql(SELECT a,y FROM (SELECT 1 AS x,2 AS y) s(a))sql">("partial_alias");
        compare.template operator()<R"sql(SELECT * FROM (SELECT 1,2) s("class","class"))sql">("keyword_alias");
        compare.template operator()<R"sql(SELECT substring(s FROM 2) FROM (SELECT s FROM (VALUES('abc'),('xyz')) v(s) ORDER BY s COLLATE "C") q)sql">("borrowed_text");
        compare.template operator()<R"sql(SELECT NOT b FROM (SELECT true AS b) s)sql">("boolean");
        compare.template operator()<R"sql(SELECT x FROM (SELECT x FROM (SELECT x FROM (VALUES(3),(1),(2)) v(x) ORDER BY x DESC) a ORDER BY x) b ORDER BY x DESC)sql">("nested_sort");
        compare.template operator()<R"sql(SELECT x,n FROM (SELECT x,count(*) AS n FROM (VALUES(1),(1),(2)) v(x) GROUP BY x) a JOIN (VALUES(1)) b(k) ON a.x=b.k)sql">("joined_aggregate");
        compare.template operator()<R"sql(SELECT a.x,b.y FROM (SELECT 1 AS x) a LEFT JOIN (SELECT 2 AS y WHERE false) b ON true)sql">("empty_outer");
        compare.template operator()<R"sql(SELECT a.x,sum(b.y) FROM (VALUES(1),(2)) a(x) JOIN (VALUES(1,10),(1,20),(2,30)) b(x,y) USING(x) GROUP BY a.x ORDER BY a.x)sql">("group_join");
        compare.template operator()<R"sql(SELECT 1 FROM (SELECT 1/x AS x FROM (VALUES(0),(1)) v(x)) s HAVING true)sql">("unused_singleton");
        compare.template operator()<R"sql(SELECT x FROM (SELECT 1/x AS x FROM (VALUES(0),(1)) v(x)) s FETCH FIRST 0 ROWS ONLY)sql">("zero_limit");
        compare.template operator()<R"sql(SELECT x FROM (VALUES(NULL::integer),(1)) a(x) FULL JOIN (VALUES(NULL::integer),(1)) b(x) USING(x) ORDER BY x)sql">("null_join");
        return 0;
    }
    require(db.insert<"t">({.id=1,.n=2,.label="one"}));
    require(db.insert<"t">({.id=2,.n=3,.label="two"}));
    allocation_probe::scope allocations;
    std::array<Parameters::workspace_type,8> scratch;
    unsigned count{};
    require(Parameters{}.execute(db.view(),{.p1=1,.p2=10},[&](auto row){require(row.v==11);++count;},scratch));require(count==1);
    using Borrowed=Q<"SELECT label FROM (SELECT label FROM t ORDER BY id) s">;
    std::array<Borrowed::workspace_type,8> borrowed;count=0;
    require(Borrowed{}.execute(db.view(),[&](auto const& row){
        require(db.get_table<"t">().with_key(++count,[&](auto const& original){require(row.label->data()==original.label->data());}));
        auto result=db.erase<"t">(1);require(!result);
    },borrowed));require(count==2);
    using Failure=Q<"SELECT x FROM (SELECT 1/$1 AS x) s">;
    std::array<Failure::workspace_type,4> failure;
    auto failed=Failure{}.execute(db.view(),{.p1=0},[](auto){require(false);},failure);require(!failed && failed.error()==ctdb::error::division_by_zero);
    using Sorted=Q<"SELECT x FROM (SELECT x FROM (VALUES(2),(1)) v(x)) s ORDER BY x">;
    std::array<Sorted::workspace_type,1> small;
    auto full=Sorted{}.execute(db.view(),[](auto){require(false);},small);require(!full && full.error()==ctdb::error::workspace_exhausted);
    using Dynamic=Q<"SELECT x FROM (SELECT $2::integer AS x) s OFFSET $1 ROWS FETCH FIRST $3 ROWS ONLY">;
    std::array<Dynamic::workspace_type,4> dynamic;
    require(Dynamic{}.execute(db.view(),{.p1=0,.p2=9,.p3=1},[](auto row){require(row.x==9);},dynamic));
    auto invalid=Dynamic{}.execute(db.view(),{.p1=-1,.p2=9,.p3=1},[](auto){require(false);},dynamic);require(!invalid && invalid.error()==ctdb::error::invalid_pagination);
    using BaseJoin=Q<"SELECT t.id,s.x FROM t JOIN (SELECT x FROM (VALUES(2),(3)) v(x)) s ON t.id=s.x">;
    std::array<BaseJoin::workspace_type,8> joined;count=0;
    require(BaseJoin{}.execute(db.view(),[&](auto row){require(row.id==2 && row.x==2);++count;},joined));require(count==1);
    using Product=Q<"SELECT a.x,b.y FROM (VALUES(1),(2)) a(x) CROSS JOIN (VALUES(3),(4)) b(y) ORDER BY a.x,b.y">;
    std::array<Product::workspace_type,2> short_parent;
    auto parent_full=Product{}.execute(db.view(),[](auto){require(false);},short_parent);
    require(!parent_full && parent_full.error()==ctdb::error::workspace_exhausted);
    using Table=Q<"SELECT count(*) AS n FROM (TABLE t) s">;
    std::array<Table::workspace_type,8> table_work;
    require(Table{}.execute(db.view(),[](auto row){require(row.n==2);},table_work));
    require(db.insert<"t">({.id=3,.n=4,.label="three"}));require(db.erase<"t">(3));
    char directory[]="/dev/shm/ctdb-derived-query-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data"}));
    for(auto const preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,8> wal(ctdb::wal_options{.preallocate_bytes=preallocate});require(wal.create(path.data()));
        using Insert=ctdb::sql::statement<"WITH v AS (SELECT id,n,label FROM (SELECT * FROM (VALUES(1,2,'a'),(2,3,'b')) AS x(id,n,label)) s) INSERT INTO t SELECT id,n,label FROM (SELECT * FROM v) s RETURNING id,label",C>;
        Insert::workspace<8> work;count=0;
        require(Insert{}.execute(wal,{},work,[&](auto row){require(row.id==static_cast<int>(++count));}));require(count==2);
        using ParameterInsert=ctdb::sql::statement<"INSERT INTO t(id,label) SELECT id,label FROM (SELECT $1::integer AS id,$2::text AS label) s RETURNING id",C>;
        ParameterInsert::workspace<8> parameter_work;
        require(ParameterInsert{}.execute(wal,{.p1=3,.p2="parameter"},parameter_work,[](auto row){require(row.id==3);}));
        using BadInsert=ctdb::sql::statement<"INSERT INTO t SELECT id,10/n,label FROM (SELECT id,n,label FROM (VALUES(4,0,'bad')) v(id,n,label)) s RETURNING id",C>;
        BadInsert::workspace<8> bad_work;
        auto rejected=BadInsert{}.execute(wal,{},bad_work,[](auto){require(false);});
        require(!rejected && rejected.error().record==ctdb::error::division_by_zero);
        require(wal.get_table<"t">().size()==3);
        require(wal.close());require(wal.open(path.data()));require(wal.get_table<"t">().size()==3);require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
