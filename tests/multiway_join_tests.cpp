#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
#include "join_fixture.hpp"
using namespace join_fixture;
using Full=Q<"SELECT t.id,u.uid,v.vid FROM t FULL JOIN u ON t.n=u.n FULL JOIN v ON u.n=v.n">;
static_assert(std::same_as<decltype(Full::result_type::id),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Full::result_type::uid),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Full::result_type::vid),std::optional<std::int32_t>>);
static_assert(!Full::needs_workspace);
using Cross=Q<"SELECT t.id,u.uid,v.vid FROM t CROSS JOIN u CROSS JOIN v">;
static_assert(std::same_as<decltype(Cross::result_type::id),std::int32_t>);
static_assert(!Cross::needs_workspace && Cross::read_tables==std::array{true,true,true});
int main(int argc,char** argv) {
    ctdb::database<C,8,8,8> db;
    seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)seed_sql();
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name){join_fixture::compare<SQL>(db,script,name);};
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t CROSS JOIN u CROSS JOIN v">("cross");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t,u,v WHERE t.n=u.n AND u.n=v.n">("comma");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t JOIN u ON t.n=u.n JOIN v ON u.n=v.n">("inner");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t LEFT JOIN u ON t.n=u.n LEFT JOIN v ON u.n=v.n">("left");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t RIGHT JOIN u ON t.n=u.n RIGHT JOIN v ON u.n=v.n">("right");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t FULL JOIN u ON t.n=u.n FULL JOIN v ON u.n=v.n">("full");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t LEFT JOIN u ON t.n=u.n RIGHT JOIN v ON u.n=v.n">("left_right");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t RIGHT JOIN u ON t.n=u.n LEFT JOIN v ON u.n=v.n">("right_left");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t FULL JOIN u ON t.n=u.n JOIN v ON coalesce(t.n,u.n)=v.n">("full_inner");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t FULL JOIN u ON t.n=u.n FULL JOIN v ON coalesce(t.n,u.n)=v.n">("full_coalesce");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t,u FULL JOIN v ON u.n=v.n WHERE t.id=1">("comma_precedence");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t LEFT JOIN u ON t.n=u.n,v WHERE v.vid=100">("comma_after_outer");
        compare.template operator()<"SELECT t.id,u.uid,a.id FROM t JOIN u ON id=uid JOIN t a ON a.id=t.id">("on_scope");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t LEFT JOIN u ON false LEFT JOIN v ON u.n=v.n">("on_false");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t LEFT JOIN u ON NULL::boolean LEFT JOIN v ON u.n=v.n">("on_null");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t FULL JOIN u ON true FULL JOIN v ON false">("full_constants");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t LEFT JOIN u ON t.n=u.n LEFT JOIN v ON u.n=v.n WHERE v.vid IS NULL">("where_after_join");
        compare.template operator()<"SELECT t.n,count(*) AS c,sum(u.uid) FILTER(WHERE v.vid IS NOT NULL) AS s FROM t LEFT JOIN u ON t.n=u.n LEFT JOIN v ON u.n=v.n GROUP BY t.n HAVING count(*)>0 ORDER BY t.n NULLS FIRST">("ordered_group");
        compare.template operator()<"SELECT DISTINCT t.id FROM t CROSS JOIN u CROSS JOIN v ORDER BY t.id DESC OFFSET 1 FETCH FIRST 1 ROW ONLY">("ordered_distinct");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t CROSS JOIN u CROSS JOIN v ORDER BY t.id,u.uid,v.vid OFFSET 1 FETCH FIRST 3 ROWS ONLY">("ordered_topk");
        compare.template operator()<"SELECT count(*) FROM t a JOIN t b ON a.id=b.id JOIN t c ON b.id=c.id JOIN t d ON c.id=d.id">("four_way");
        compare.template operator()<"SELECT a.id,b.uid,c.vid FROM (SELECT * FROM t) a LEFT JOIN (TABLE u) b ON a.n=b.n LEFT JOIN (TABLE v) c ON b.n=c.n">("derived");
        compare.template operator()<"WITH x AS (SELECT * FROM t),y AS (SELECT * FROM u) SELECT x.id,y.uid,v.vid FROM x LEFT JOIN y ON x.n=y.n LEFT JOIN v ON y.n=v.n">("cte");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM (SELECT * FROM t WHERE false) t FULL JOIN u ON t.n=u.n FULL JOIN v ON u.n=v.n">("empty_left");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t FULL JOIN (SELECT * FROM u WHERE false) u ON t.n=u.n FULL JOIN v ON u.n=v.n">("empty_middle");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t FULL JOIN u ON t.n=u.n FULL JOIN (SELECT * FROM v WHERE false) v ON u.n=v.n">("empty_right");
        compare.template operator()<"SELECT count(*) FROM (SELECT * FROM t WHERE false) t FULL JOIN (SELECT * FROM u WHERE false) u ON t.n=u.n FULL JOIN (SELECT * FROM v WHERE false) v ON u.n=v.n">("all_empty");
        compare.template operator()<"SELECT a.x,b.y,c.z FROM (VALUES(1),(2)) a(x) LEFT JOIN (VALUES(1)) b(y) ON a.x=b.y FULL JOIN (VALUES(2),(3)) c(z) ON b.y=c.z">("values");
        compare.template operator()<"SELECT t.id FROM t JOIN u ON t.n=u.n JOIN v ON u.n=v.n UNION SELECT t.id FROM t CROSS JOIN u CROSS JOIN v WHERE t.n IS NULL">("set");
        compare.template operator()<"SELECT count(*) FROM t a,t b,t c,t d,t e,t f,t g,t h WHERE a.id=b.id AND b.id=c.id AND c.id=d.id AND d.id=e.id AND e.id=f.id AND f.id=g.id AND g.id=h.id">("eight_way");
        return 0;
    }
    allocation_probe::scope allocations;
    std::size_t count{};
    require(Cross{}.execute(db.view(),[&](auto const&) {
        ++count;
        require(db.get_table<"t">().has_readers() && db.get_table<"u">().has_readers() && db.get_table<"v">().has_readers());
        require(!db.erase<"t">(1));require(!db.erase<"u">(10));require(!db.erase<"v">(100));
    }));require(count==27);
    require(!db.get_table<"t">().has_readers() && !db.get_table<"u">().has_readers() && !db.get_table<"v">().has_readers());
    count=0;require(Full{}.execute(db.view(),[&](auto const&){++count;}));require(count==7);
    using Borrowed=Q<"SELECT t.id,t.label FROM t JOIN u ON t.n=u.n JOIN v ON u.n=v.n WHERE t.id=$1">;
    require(Borrowed{}.execute(db.view(),{.p1=1},[&](auto row) {
        require(row.id==1 && row.label=="one");
        require(db.get_table<"t">().with_key(1,[&](auto const& original){require(row.label->data()==original.label->data());}));
    }));
    using Sorted=Q<"SELECT t.id,u.uid,v.vid FROM t CROSS JOIN u CROSS JOIN v ORDER BY t.id,u.uid,v.vid">;
    std::array<Sorted::workspace_type,2> small;
    auto exhausted=Sorted{}.execute(db.view(),[](auto){require(false);},small);
    require(!exhausted && exhausted.error()==ctdb::error::workspace_exhausted);
    using Failure=Q<"SELECT t.id FROM t JOIN u ON t.n=u.n JOIN v ON 1/$1=v.n">;
    auto failed=Failure{}.execute(db.view(),{.p1=0},[](auto){require(false);});
    require(!failed && failed.error()==ctdb::error::division_by_zero);
    using Stopped=Q<"SELECT t.id FROM t CROSS JOIN u CROSS JOIN v LIMIT 1">;
    count=0;require(Stopped{}.execute(db.view(),[&](auto){++count;}));require(count==1);
    require(db.insert<"v">({400,1}));count=0;
    require(Borrowed{}.execute(db.view(),{.p1=1},[&](auto){++count;}));require(count==2);
    require(db.erase<"v">(400));
    char directory[]="/dev/shm/ctdb-multiway-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    for(auto preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,8,8,8> wal(ctdb::wal_options{.preallocate_bytes=preallocate});require(wal.create(path.data()));
        require(wal.begin());require(wal.insert<"t">({1,1,"source"}));require(wal.insert<"u">({10,1}));require(wal.insert<"v">({100,1}));require(wal.commit());
        using Insert=ctdb::sql::statement<"INSERT INTO t SELECT t.id+10,t.n,t.label FROM t JOIN u ON t.n=u.n JOIN v ON u.n=v.n RETURNING id,label",C>;
        Insert::workspace<8> work;count=0;
        require(Insert{}.execute(wal,{},work,[&](auto row){require(row.id==11 && row.label=="source");++count;}));require(count==1);
        require(wal.close());require(wal.open(path.data()));require(wal.get_table<"t">().size()==2);require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
