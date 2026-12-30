#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,label TEXT)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Parameters=Q<"SELECT x+$2 AS v FROM (VALUES($1::integer),(2)) AS v(x) WHERE x>0 ORDER BY v">;
static_assert(std::same_as<decltype(Parameters::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Parameters::parameters::p2),std::optional<std::int32_t>>);
static_assert(Q<"SELECT * FROM (VALUES(1),(2),(3)) AS v">::output_capacity(100)==3);
using Names=Q<R"sql(SELECT * FROM (VALUES(1,2)) AS v("class","class"))sql">;
static_assert(Names::plan.outputs[0].sql_identifier.view()=="class" && Names::plan.outputs[1].sql_identifier.view()=="class");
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
                            else std::print("{}",v);
                        }
                    }
                    std::putchar('\n');
                },work));
            }
        };
        compare.template operator()<"SELECT * FROM (VALUES(2),(NULL),(1)) v(k) WHERE k=k ORDER BY k">("null_filter");
        compare.template operator()<"SELECT v.* FROM (VALUES(2,'b'),(1,'a')) AS v(x,y) ORDER BY x">("qualified_star");
        compare.template operator()<"SELECT * FROM (VALUES(1,2)) AS v">("default_names");
        compare.template operator()<"SELECT a,column2 FROM (VALUES(1,2)) AS v(a)">("partial_names");
        compare.template operator()<"SELECT -x AS x FROM (VALUES(1),(2)) AS v(x) ORDER BY x">("output_precedence");
        compare.template operator()<"SELECT -x AS x,count(*) FROM (VALUES(1),(1),(2)) AS v(x) GROUP BY x ORDER BY x">("group_precedence");
        compare.template operator()<"SELECT x+1 AS n FROM (VALUES(1),(2)) AS v(x) WHERE x BETWEEN 1 AND 2 ORDER BY n DESC">("expressions");
        compare.template operator()<"SELECT count(*),sum(x),min(x),max(x) FROM (VALUES(1),(2),(NULL)) AS v(x)">("aggregates");
        compare.template operator()<"SELECT count(DISTINCT x),sum(x) FILTER(WHERE x>1) FROM (VALUES(1),(2),(2),(NULL)) AS v(x)">("distinct_filter");
        compare.template operator()<"SELECT x,count(*) FROM (VALUES(1),(1),(2)) AS v(x) GROUP BY x HAVING count(*)>1 ORDER BY x">("having");
        compare.template operator()<"SELECT x%2,sum(x) FROM (VALUES(1),(2),(3)) AS v(x) GROUP BY x%2 ORDER BY x%2">("group_expression");
        compare.template operator()<"SELECT count(*) FROM (VALUES(1),(2)) AS v(x) WHERE false GROUP BY ()">("empty_group");
        compare.template operator()<"SELECT DISTINCT x FROM (VALUES(1),(2),(1)) AS v(x) ORDER BY x DESC">("distinct");
        compare.template operator()<"SELECT x FROM (VALUES(3),(1),(2),(2)) AS v(x) ORDER BY x OFFSET 1 ROW FETCH NEXT 1 ROW WITH TIES">("fetch_ties");
        compare.template operator()<"SELECT 1 FROM (VALUES(0),(1)) AS v(x) WHERE 1/x=1 HAVING true">("singleton_no_scan");
        compare.template operator()<R"sql(SELECT x IS NULL,COALESCE(x,'fallback') FROM (VALUES(NULL),('a')) AS v(x) ORDER BY x COLLATE "C")sql">("text_null");
        compare.template operator()<"SELECT length(s),substring(s FROM 2 FOR 1) FROM (VALUES('abc'),('éΩ')) AS v(s) ORDER BY s COLLATE \"C\"">("strings");
        compare.template operator()<"SELECT x FROM (VALUES(1::bigint),(2::integer)) AS v(x) ORDER BY x">("integer_common_type");
        compare.template operator()<"SELECT NOT b FROM (VALUES(true),(false),(NULL)) AS v(b) ORDER BY b">("booleans");
        compare.template operator()<R"sql(SELECT * FROM (VALUES(1,2)) AS "V"("select","select"))sql">("duplicate_labels");
        compare.template operator()<R"sql(SELECT b FROM (VALUES('\x00ff'::bytea),('\x80'::bytea)) AS v(b) ORDER BY b)sql">("binary");
        compare.template operator()<"SELECT x FROM (VALUES(2),(1)) AS v(x) ORDER BY x+1">("hidden_order");
        compare.template operator()<"SELECT y FROM (VALUES(1,2),(2,1)) AS v(x,y) GROUP BY x,y ORDER BY x">("hidden_group");
        compare.template operator()<"SELECT x FROM (VALUES(1),(1),(2)) AS v(x) GROUP BY x HAVING sum(x)>1 ORDER BY x">("hidden_reduction");
        return 0;
    }
    allocation_probe::scope allocations;
    std::array<Parameters::workspace_type,4> scratch;
    unsigned count{};
    require(Parameters{}.execute(db.view(),{.p1=1,.p2=10},[&](auto row){require(row.v==static_cast<int>(11+count++));},scratch));require(count==2);
    using Borrowed=Q<"SELECT s FROM (VALUES($1::text),('literal')) AS v(s)">;
    constexpr std::string_view text="borrowed";count=0;
    require(Borrowed{}.execute(db.view(),{.p1=text},[&](auto row){if(count++==0)require(row.s->data()==text.data());}));require(count==2);
    using Failure=Q<"SELECT x FROM (VALUES(1),(1/$1)) AS v(x)">;
    auto failed=Failure{}.execute(db.view(),{.p1=0},[](auto){require(false);});require(!failed && failed.error()==ctdb::error::division_by_zero);
    using Sorted=Q<"SELECT x FROM (VALUES(2),(1)) AS v(x) ORDER BY x">;
    std::array<Sorted::workspace_type,1> small;
    auto full=Sorted{}.execute(db.view(),[](auto){require(false);},small);require(!full && full.error()==ctdb::error::workspace_exhausted);
    char directory[]="/dev/shm/ctdb-derived-values-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data"}));
    for(auto const preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,8> wal(ctdb::wal_options{.preallocate_bytes=preallocate});require(wal.create(path.data()));
        using Insert=ctdb::sql::statement<"WITH v AS (SELECT id,n,label FROM (VALUES(1,2,'a'),(2,3,'b')) AS x(id,n,label)) INSERT INTO t SELECT id,n,label FROM v RETURNING id,label",C>;
        Insert::workspace<8> work;count=0;
        require(Insert{}.execute(wal,{},work,[&](auto row){require(row.id==static_cast<int>(++count));}));require(count==2);
        require(wal.close());require(wal.open(path.data()));require(wal.get_table<"t">().size()==2);require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
