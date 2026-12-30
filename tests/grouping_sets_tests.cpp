#include <ctdb/storage_api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER,v INTEGER,s VARCHAR(16))",16>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Rollup=Q<"SELECT a,b,grouping(a,b) AS g,sum(v) AS s,count(*) AS n FROM t GROUP BY ROLLUP(a,b)">;
static_assert(Rollup::plan.groups.size==3);
static_assert(Rollup::scratch_capacity(16)==48 && Rollup::output_capacity(16)==48);
static_assert(std::same_as<decltype(Rollup::result_type::g),std::int32_t>);
static_assert(Q<"SELECT a FROM t GROUP BY DISTINCT CUBE(a,a)">::plan.groups.size==2);
static_assert(Q<"SELECT a FROM t GROUP BY CUBE(a,a)">::plan.groups.size==4);
template<class Row>void print_row(Row const& row) {
    bool first=true;
    template for(constexpr auto member:std::define_static_array(ctdb::detail::members<Row>())) {
        if(!first)std::print("|");
        first=false;
        auto const& field=row.[:member:];
        if(ctdb::sql::detail::present(field)) {
            auto const& value=ctdb::sql::detail::unbox(field);
            using V=std::remove_cvref_t<decltype(value)>;
            if constexpr(std::integral<V>)std::print("{}",value);
            else if constexpr(requires{value.to_chars(static_cast<char*>(nullptr),static_cast<char*>(nullptr));}) {
                std::array<char,ctdb::decimal_value::text_capacity> buffer;
                auto const written=value.to_chars(buffer.data(),buffer.data()+buffer.size());require(written.ec==std::errc{});
                std::print("{}",std::string_view(buffer.data(),written.ptr));
            } else std::print("{}",std::string_view(value));
        }
    }
    std::println("");
}
struct observed_source {
    using row_type=T::row_type;using key_type=std::int32_t;
    ctdb::table<row_type,16> const& rows;
    mutable unsigned scans{},probes{};
    bool for_each_while(auto&& visitor) const {++scans;return rows.for_each_while(std::forward<decltype(visitor)>(visitor));}
    bool with_key(key_type key,auto&& visitor) const {++probes;return rows.with_key(key,std::forward<decltype(visitor)>(visitor));}
    void read_scope(auto&& visitor) const {rows.read_scope(std::forward<decltype(visitor)>(visitor));}
};
void contracts(ctdb::table<T::row_type,16> const& table) {
    using Point=Q<"SELECT a,b,grouping(a,b) AS g,count(*) AS n FROM t WHERE id=1 GROUP BY CUBE(a,b)">;
    static_assert(Point::uses_primary_key_lookup);
    observed_source source{table};auto db=ctdb::sql::bind<C>(source);
    std::array<Point::workspace_type,Point::scratch_capacity(1)> work;unsigned rows{};
    require(Point{}.execute(db,[&](auto const& row){++rows;require(row.n==1);},work));
    require(rows==4 && source.scans==0 && source.probes==1);
    rows=0;std::span<Point::workspace_type> small(work.data(),work.size()-1);
    auto const failed=Point{}.execute(db,[&](auto const&){++rows;},small);
    require(!failed && failed.error()==ctdb::error::workspace_exhausted && rows==0);
    using Membership=Q<"SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b) EXCEPT ALL SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b)">;
    std::array<Membership::workspace_type,Membership::scratch_capacity(7)> membership;rows=0;
    require(Membership{}.execute(db,[&](auto const&){++rows;},membership));require(rows==0);
    using Empty=Q<"SELECT count(*) AS n FROM t EXCEPT ALL SELECT count(*) AS n FROM t">;
    static_assert(Empty::output_capacity(0)==1 && Empty::scratch_capacity(0)==2);
    ctdb::table<T::row_type,16> empty;
    std::array<Empty::workspace_type,Empty::scratch_capacity(0)> zero;rows=0;
    require(Empty{}.execute(ctdb::sql::bind<C>(empty),[&](auto const&){++rows;},zero));require(rows==0);
    source.scans=source.probes=0;
    using Scan=Q<"SELECT a,b,grouping(a,b) AS g,count(*) AS n FROM t GROUP BY CUBE(a,b)">;
    std::array<Scan::workspace_type,Scan::scratch_capacity(16)> scan;
    require(Scan{}.execute(db,[](auto const&){},scan));require(source.scans==1 && source.probes==0);
    using Overflow=Q<"SELECT a,sum(v*60000000)::INTEGER AS v FROM t GROUP BY GROUPING SETS(a,())">;
    std::array<Overflow::workspace_type,Overflow::scratch_capacity(16)> overflow;rows=0;
    auto const rejected=Overflow{}.execute(db,[&](auto const&){++rows;},overflow);
    require(!rejected && rejected.error()==ctdb::error::numeric_overflow && rows==0);
}
void durable_groups() {
    using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER GENERATED ALWAYS AS IDENTITY PRIMARY KEY,a INTEGER,n BIGINT)",16>;
    using Catalog=ctdb::sql::catalog<T,U>;
    using Insert=ctdb::sql::statement<"INSERT INTO u(a,n) SELECT a,count(*) FROM t GROUP BY CUBE(a,b) RETURNING id,a,n",Catalog>;
    char directory[]="/dev/shm/ctdb-grouping-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<Catalog,16384,16,64> db;require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,1,1,10,"x"}));require(db.insert<"t">({2,1,2,11,"y"}));require(db.insert<"t">({3,2,2,12,"z"}));require(db.commit());
    Insert::workspace<16> work;unsigned rows{};
    require(Insert{}.execute(db,{},work,[&](auto const& row){++rows;require(row.id==static_cast<int>(rows));require(row.n && *row.n>0);}));
    require(rows==8);auto const sequence=db.committed_sequence();
    require(db.compact());require(db.close());require(db.open(path.data()));require(db.committed_sequence()==sequence);
    require(db.get_table<"u">().size()==8);
    unsigned recovered{};db.get_table<"u">().for_each([&](auto const& row){++recovered;require(row.n && *row.n>0);});require(recovered==rows);
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
using Difference=Q<"SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b) EXCEPT ALL SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b)">;
static_assert(Difference::output_capacity(7)==28 && Difference::scratch_capacity(7)==56);
static_assert(Q<"SELECT count(*) FROM t">::output_capacity(0)==1);
using Nonnull=ctdb::sql::catalog<ctdb::sql::create_table<"CREATE TABLE n(id INTEGER PRIMARY KEY,a INTEGER NOT NULL,b INTEGER NOT NULL)",8>>;
using Lift=ctdb::sql::query<"SELECT a,b FROM n GROUP BY a,ROLLUP(b)",Nonnull>;
static_assert(std::same_as<decltype(Lift::result_type::a),std::int32_t>);
static_assert(std::same_as<decltype(Lift::result_type::b),std::optional<std::int32_t>>);
using LiftExpression=ctdb::sql::query<"SELECT a+1 AS x FROM n GROUP BY ROLLUP(a)",Nonnull>;
static_assert(std::same_as<decltype(LiftExpression::result_type::x),std::optional<std::int32_t>>);
using AliasIdentity=ctdb::sql::query<"SELECT a AS x,a AS y FROM n GROUP BY x,ROLLUP(y)",Nonnull>;
static_assert(std::same_as<decltype(AliasIdentity::result_type::x),std::int32_t>);
static_assert(std::same_as<decltype(AliasIdentity::result_type::y),std::optional<std::int32_t>>);
using ExpressionIdentity=ctdb::sql::query<"SELECT a+1 AS x,a+1 AS y FROM n GROUP BY x,ROLLUP(y)",Nonnull>;
static_assert(std::same_as<decltype(ExpressionIdentity::result_type::x),std::int32_t>);
static_assert(std::same_as<decltype(ExpressionIdentity::result_type::y),std::optional<std::int32_t>>);
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    ctdb::table<T::row_type,16> table;
    require(table.insert({1,1,1,10,"x"}));require(table.insert({2,1,1,10,"x"}));
    require(table.insert({3,1,2,12,"y"}));require(table.insert({4,2,2,13,"y"}));
    require(table.insert({5,std::nullopt,1,14,std::nullopt}));require(table.insert({6,1,std::nullopt,std::nullopt,""}));
    require(table.insert({7,std::nullopt,std::nullopt,14,"z"}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,a INTEGER,b INTEGER,v INTEGER,s VARCHAR(16)); INSERT INTO t VALUES(1,1,1,10,'x'),(2,1,1,10,'x'),(3,1,2,12,'y'),(4,2,2,13,'y'),(5,NULL,1,14,NULL),(6,1,NULL,NULL,''),(7,NULL,NULL,14,'z');");
    allocation_probe::scope allocations;unsigned cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL>() {
        ++cases;
        if(script){std::println("\\echo CASE group_{}\n{};",cases,SQL.view());return;}
        if(oracle)std::println("CASE group_{}",cases);
        std::array<typename Q<SQL>::workspace_type,Q<SQL>::scratch_capacity(128)> work;
        auto const result=Q<SQL>{}.execute(db,[&](auto const& row){if(oracle)print_row(row);},work);
        if(!result)std::println(stderr,"case {}: error {}",cases,static_cast<int>(result.error()));
        require(result);
    };
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s,count(*) AS n,max(v) AS m FROM t GROUP BY ROLLUP(a,b) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s,count(*) AS n FROM t GROUP BY CUBE(a,b) ORDER BY g,a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(b,a) AS g FROM t GROUP BY GROUPING SETS((a),(b),()) ORDER BY g,a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,a,b) AS g FROM t GROUP BY ROLLUP(a,b) ORDER BY g,a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY GROUPING SETS((a,b),a,a,(),()) ORDER BY a,b,n)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY DISTINCT GROUPING SETS((a,b),a,a,(),()) ORDER BY a,b,n)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY ALL ROLLUP(a,b),ROLLUP(a,b) ORDER BY a,b,n)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY DISTINCT ROLLUP(a,b),ROLLUP(a,b) ORDER BY a,b,n)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY a,ROLLUP(b) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY ROLLUP((a,b)) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY CUBE((a,b)) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY GROUPING SETS(ROLLUP(a,b),CUBE(a,b),()) ORDER BY g,a,b,s)sql">();
    check.template operator()<R"sql(SELECT sum(v) AS s,count(*) AS n FROM t GROUP BY GROUPING SETS((),GROUPING SETS((),GROUPING SETS(()))))sql">();
    check.template operator()<R"sql(SELECT sum(v) AS s FROM t GROUP BY GROUPING SETS((),GROUPING SETS((),GROUPING SETS(((a,b))))) ORDER BY s)sql">();
    check.template operator()<R"sql(SELECT sum(v) AS s FROM t GROUP BY GROUPING SETS(GROUPING SETS((a,(b)))) ORDER BY s)sql">();
    check.template operator()<R"sql(SELECT sum(v) AS s FROM t GROUP BY GROUPING SETS((a,(a,b)),GROUPING SETS((a,(a,b)),a)) ORDER BY s)sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s,count(*) AS n FROM t WHERE FALSE GROUP BY GROUPING SETS((a,b),a))sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s,count(*) AS n FROM t WHERE FALSE GROUP BY GROUPING SETS((a,b),()))sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s,count(*) AS n FROM t WHERE FALSE GROUP BY GROUPING SETS((a,b),(),(),()))sql">();
    check.template operator()<R"sql(SELECT sum(v) AS s,count(*) AS n FROM t WHERE FALSE GROUP BY GROUPING SETS((),(),()))sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t WHERE FALSE GROUP BY CUBE(a,b))sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t WHERE id=1 GROUP BY CUBE(a,b) ORDER BY g,a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t WHERE a IS NULL GROUP BY CUBE(a,b) ORDER BY g,a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) HAVING a IS NULL ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) HAVING b IS NULL ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,count(*) AS n FROM t GROUP BY ROLLUP(a) HAVING a IS DISTINCT FROM 1 ORDER BY a)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY GROUPING SETS((a,b),a) HAVING a>1 AND b>1 ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY ROLLUP(a),b HAVING b>1 ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,count(*) AS n FROM t GROUP BY ROLLUP(a) HAVING count(*)>2 ORDER BY a)sql">();
    check.template operator()<R"sql(SELECT a,grouping(a) AS g FROM t GROUP BY ROLLUP(a) HAVING grouping(a)>0)sql">();
    check.template operator()<R"sql(SELECT a,count(*) AS n FROM t GROUP BY ROLLUP(a) HAVING FALSE)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(DISTINCT v) AS s,count(DISTINCT v) AS n FROM t GROUP BY CUBE(a,b) ORDER BY g,a,b)sql">();
    check.template operator()<R"sql(SELECT a,grouping(a) AS g,sum(DISTINCT a) AS s,count(DISTINCT a) AS n FROM t GROUP BY ROLLUP(a) ORDER BY g,a)sql">();
    check.template operator()<R"sql(SELECT a,grouping(a) AS g,sum(v) FILTER(WHERE a=1) AS s,count(*) FILTER(WHERE b IS NULL) AS n FROM t GROUP BY ROLLUP(a) ORDER BY g,a)sql">();
    check.template operator()<R"sql(SELECT a,grouping(a) AS g,avg(v) AS s,var_pop(v) AS n FROM t GROUP BY ROLLUP(a) ORDER BY g,a)sql">();
    check.template operator()<R"sql(SELECT a+1 AS x,b+2 AS y,grouping(a+1,b+2) AS g,sum(v) AS s FROM t GROUP BY ROLLUP(a+1,b+2) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT (a+b)*2 AS x,grouping(a+b) AS g,sum(v) AS s FROM t GROUP BY ROLLUP(a+b) ORDER BY x)sql">();
    check.template operator()<R"sql(SELECT a+1 AS x,grouping(a) AS g,sum(v) AS s FROM t GROUP BY ROLLUP(a) ORDER BY x)sql">();
    check.template operator()<R"sql(SELECT coalesce(a,-1) AS x,coalesce(b,-1) AS y,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) ORDER BY coalesce(a,0)+coalesce(b,0),a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY ROLLUP(1,2) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a AS x,b AS y,count(*) AS n FROM t GROUP BY ROLLUP(x,y) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT a AS x,a AS y,grouping(a) AS g,count(*) AS n FROM t GROUP BY ROLLUP(a) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT DISTINCT a FROM t GROUP BY GROUPING SETS(a,b,()) ORDER BY a)sql">();
    check.template operator()<R"sql(SELECT DISTINCT a,b FROM t GROUP BY ROLLUP(a,b),ROLLUP(a,b) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT DISTINCT ON(a) a,b,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) ORDER BY a,b OFFSET 2 FETCH FIRST 2 ROWS ONLY)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) ORDER BY a,b FETCH FIRST 1 ROW WITH TIES)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) ORDER BY b DESC,a DESC)sql">();
    check.template operator()<R"sql(SELECT a,b,grouping(a,b) AS g,sum(v) AS s FROM t GROUP BY ROLLUP(a,b) ORDER BY a NULLS FIRST,b NULLS FIRST)sql">();
    check.template operator()<R"sql(SELECT s,grouping(s) AS g,count(*) AS n FROM t GROUP BY ROLLUP(s) ORDER BY s COLLATE "C")sql">();
    check.template operator()<R"sql(SELECT s||'!' AS x,grouping(s||'!') AS g,count(*) AS n FROM t GROUP BY ROLLUP(s||'!') ORDER BY 1)sql">();
    check.template operator()<R"sql(SELECT CASE grouping(a) WHEN 1 THEN -1 ELSE a END AS x,count(*) AS n FROM t GROUP BY ROLLUP(a) ORDER BY x)sql">();
    check.template operator()<R"sql(SELECT CASE WHEN grouping(a)>0 THEN 100 ELSE a+10 END AS x,count(*) AS n FROM t GROUP BY ROLLUP(a) ORDER BY x)sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s FROM (SELECT a,b,v FROM t) q GROUP BY ROLLUP(a,b) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,sum(v) AS s FROM (VALUES(1,1,10),(1,2,11),(2,2,12)) q(a,b,v) GROUP BY CUBE(a,b) ORDER BY a,b)sql">();
    check.template operator()<R"sql(WITH q AS (SELECT a,b,v FROM t) SELECT a,b,sum(v) AS s FROM q GROUP BY ROLLUP(a,b) ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,b,s FROM (SELECT a,b,sum(v) AS s FROM t GROUP BY ROLLUP(a,b)) q WHERE b IS NULL ORDER BY a,b)sql">();
    check.template operator()<R"sql(WITH q AS (SELECT a,b,sum(v) AS s FROM t GROUP BY ROLLUP(a,b)) SELECT a,b,s FROM q WHERE b IS NULL ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,sum(v) AS s FROM t GROUP BY ROLLUP(a) UNION ALL SELECT a,sum(v) AS s FROM t GROUP BY CUBE(a) ORDER BY a,s)sql">();
    check.template operator()<R"sql(SELECT x.a,y.b,grouping(x.a,y.b) AS g,sum(x.v) AS s FROM t x JOIN t y ON x.id=y.id GROUP BY CUBE(x.a,y.b) ORDER BY g,x.a,y.b)sql">();
    check.template operator()<R"sql(SELECT x.a,y.b,grouping(x.a,y.b) AS g,count(*) AS n FROM t x LEFT JOIN t y ON x.id=y.id AND y.id=1 GROUP BY CUBE(x.a,y.b) ORDER BY g,x.a,y.b)sql">();
    check.template operator()<R"sql(SELECT 1 AS one GROUP BY ROLLUP(one) ORDER BY one NULLS FIRST)sql">();
    check.template operator()<R"sql(SELECT 1 AS one GROUP BY GROUPING SETS((),(),()))sql">();
    check.template operator()<R"sql(SELECT 1 AS one FROM t WHERE FALSE GROUP BY GROUPING SETS((),(),()))sql">();
    check.template operator()<R"sql(SELECT a,grouping(a) AS g FROM t GROUP BY a ORDER BY a)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY ROLLUP(a,b),() ORDER BY a,b)sql">();
    check.template operator()<R"sql(SELECT a,count(*) AS n FROM t GROUP BY CUBE(a,a) ORDER BY a,n)sql">();
    check.template operator()<R"sql(SELECT a,count(*) AS n FROM t GROUP BY DISTINCT CUBE(a,a) ORDER BY a,n)sql">();
    check.template operator()<R"sql(SELECT count(*) AS n FROM t GROUP BY GROUPING SETS(()) HAVING count(*)>0)sql">();
    check.template operator()<R"sql(SELECT count(*) AS n FROM t WHERE FALSE GROUP BY GROUPING SETS(()) HAVING count(*)>0)sql">();
    check.template operator()<R"sql(SELECT a,grouping(a) AS g FROM t WHERE FALSE GROUP BY ROLLUP(a) HAVING grouping(a)=1)sql">();
    check.template operator()<R"sql(SELECT 10/a AS x FROM (VALUES(0),(1),(2)) q(a) GROUP BY ROLLUP(a) HAVING a<>0 ORDER BY x)sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b) EXCEPT ALL SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b))sql">();
    check.template operator()<R"sql(SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b) INTERSECT ALL SELECT a,b,count(*) AS n FROM t GROUP BY CUBE(a,b))sql">();
    check.template operator()<R"sql(SELECT a AS x,a AS y FROM t GROUP BY x,ROLLUP(y) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT a AS y,a AS x,a+1 AS z FROM t GROUP BY x,ROLLUP(y) ORDER BY x,y,z)sql">();
    check.template operator()<R"sql(SELECT a+1 AS x,a+1 AS y FROM t GROUP BY x,ROLLUP(y) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT a+1 AS y,a+1 AS x,(a+1)*2 AS z FROM t GROUP BY x,ROLLUP(y) ORDER BY x,y,z)sql">();
    check.template operator()<R"sql(SELECT a AS x,a AS y FROM t GROUP BY 1,ROLLUP(2) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT a AS y,a AS x,grouping(a) AS g,a+1 AS z FROM t GROUP BY x,ROLLUP(y) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT a+1 AS y,a+1 AS x,grouping(a+1) AS g,(a+1)*2 AS z FROM t GROUP BY x,ROLLUP(y) ORDER BY x,y)sql">();
    check.template operator()<R"sql(SELECT a+1 AS z,a+1 AS y,a+1 AS x,grouping(a+1) AS g FROM t GROUP BY x,ROLLUP(y) ORDER BY x,y)sql">();
    if(!script && !oracle){contracts(table);durable_groups();}
    if(!script)require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    require(cases==83);
}
