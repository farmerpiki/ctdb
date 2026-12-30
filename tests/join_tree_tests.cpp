#include <ctdb/storage_api.hpp>
#include "join_fixture.hpp"
#include "allocation_probe.hpp"
using namespace join_fixture;
using Full=Q<"SELECT n,t.id,u.uid,v.vid FROM t FULL JOIN (u FULL JOIN v USING(n)) USING(n)">;
static_assert(std::same_as<decltype(Full::result_type::n),std::optional<std::int32_t>>);
static_assert(!Full::needs_workspace);
using Width=Q<"SELECT n FROM (VALUES(1::smallint)) a(n) FULL JOIN (VALUES(2::bigint)) b(n) USING(n) FULL JOIN (VALUES(3::integer)) c(n) USING(n)">;
static_assert(std::same_as<decltype(Width::result_type::n),std::optional<std::int64_t>>);
int main(int argc,char** argv) {
    ctdb::database<C,8,8,8> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)seed_sql();
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name){join_fixture::compare<SQL>(db,script,name);};
        compare.template operator()<"SELECT * FROM t JOIN u USING(n) JOIN v USING(n)">("inner_using");
        compare.template operator()<"SELECT * FROM t LEFT JOIN u USING(n) LEFT JOIN v USING(n)">("left_using");
        compare.template operator()<"SELECT * FROM t RIGHT JOIN u USING(n) RIGHT JOIN v USING(n)">("right_using");
        compare.template operator()<"SELECT * FROM t FULL JOIN u USING(n) FULL JOIN v USING(n)">("full_using");
        compare.template operator()<"SELECT * FROM t NATURAL JOIN u NATURAL JOIN v">("inner_natural");
        compare.template operator()<"SELECT * FROM t NATURAL LEFT JOIN u NATURAL LEFT JOIN v">("left_natural");
        compare.template operator()<"SELECT * FROM t NATURAL RIGHT JOIN u NATURAL RIGHT JOIN v">("right_natural");
        compare.template operator()<"SELECT * FROM t NATURAL FULL JOIN u NATURAL FULL JOIN v">("full_natural");
        compare.template operator()<"SELECT n,t.n AS tn,u.n AS un,v.n AS vn FROM t FULL JOIN u USING(n) FULL JOIN v USING(n)">("qualified_keys");
        compare.template operator()<"SELECT t.*,u.*,v.* FROM t FULL JOIN u USING(n) FULL JOIN v USING(n)">("qualified_stars");
        compare.template operator()<"SELECT * FROM t FULL JOIN (u FULL JOIN v USING(n)) USING(n)">("right_tree");
        compare.template operator()<"SELECT * FROM ((t FULL JOIN u USING(n)) FULL JOIN v USING(n))">("left_tree");
        compare.template operator()<"SELECT * FROM t NATURAL FULL JOIN (u NATURAL FULL JOIN v)">("natural_tree");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t LEFT JOIN (u JOIN v ON u.n=v.n) ON t.n=u.n">("nested_on");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM (t LEFT JOIN u ON t.n=u.n) JOIN v ON u.n=v.n">("different_association");
        compare.template operator()<"SELECT n,count(*) AS c,sum(uid) AS s FROM t FULL JOIN u USING(n) FULL JOIN v USING(n) GROUP BY n HAVING count(*)>0 ORDER BY n NULLS FIRST">("ordered_group");
        compare.template operator()<"SELECT DISTINCT n FROM t FULL JOIN u USING(n) FULL JOIN v USING(n) ORDER BY n NULLS LAST">("ordered_distinct");
        compare.template operator()<"SELECT n AS key FROM t FULL JOIN u USING(n) FULL JOIN v USING(n) ORDER BY key NULLS FIRST FETCH FIRST 3 ROWS ONLY">("ordered_alias");
        compare.template operator()<"SELECT id AS n FROM t JOIN u USING(n) JOIN v USING(n) ORDER BY n DESC">("ordered_shadow_alias");
        compare.template operator()<"SELECT n FROM t FULL JOIN u USING(n) FULL JOIN v USING(n) WHERE n=2 OR n IS NULL">("where_merged");
        compare.template operator()<"SELECT n FROM t FULL JOIN u USING(n) JOIN (SELECT vid,n AS vn FROM v) c ON n=c.vn">("on_merged");
        compare.template operator()<"SELECT t.id,u.uid,v.vid FROM t,(u LEFT JOIN v USING(n)) WHERE t.n=u.n">("comma_tree");
        compare.template operator()<"SELECT * FROM (t LEFT JOIN (SELECT * FROM u) u USING(n)) FULL JOIN (TABLE v) v USING(n)">("derived_in_tree");
        compare.template operator()<"WITH x AS (SELECT * FROM t),y AS (SELECT * FROM u) SELECT * FROM x FULL JOIN (y FULL JOIN v USING(n)) USING(n)">("cte_tree");
        compare.template operator()<"SELECT n FROM (VALUES(1::smallint)) a(n) FULL JOIN (VALUES(2::bigint)) b(n) USING(n) FULL JOIN (VALUES(3::integer)) c(n) USING(n)">("widening");
        compare.template operator()<"SELECT * FROM (VALUES(1,2,3)) a(x,y,z) FULL JOIN (VALUES(1,2,4)) b(x,y,w) USING(y,x) FULL JOIN (VALUES(1,2,5)) c(x,y,v) USING(x,y)">("key_order");
        compare.template operator()<"SELECT * FROM (VALUES(1)) a(x) NATURAL FULL JOIN ((VALUES(2)) b(y) NATURAL FULL JOIN (VALUES(3)) c(z))">("no_common_keys");
        compare.template operator()<"SELECT * FROM (SELECT * FROM t WHERE false) t FULL JOIN (u FULL JOIN v USING(n)) USING(n)">("empty_left");
        compare.template operator()<"SELECT * FROM t FULL JOIN ((SELECT * FROM u WHERE false) u FULL JOIN v USING(n)) USING(n)">("empty_middle");
        compare.template operator()<"SELECT * FROM t FULL JOIN (u FULL JOIN (SELECT * FROM v WHERE false) v USING(n)) USING(n)">("empty_right");
        compare.template operator()<"SELECT n FROM t NATURAL FULL JOIN u NATURAL FULL JOIN v UNION SELECT n FROM t">("set");
        compare.template operator()<"SELECT count(*) FROM (t a JOIN t b USING(id)) JOIN (t c JOIN t d USING(id)) USING(id)">("four_way_tree");
        compare.template operator()<"SELECT * FROM (SELECT id AS x,n AS x,label FROM t) a NATURAL LEFT JOIN (SELECT uid FROM u) b NATURAL LEFT JOIN (SELECT vid FROM v) c">("duplicate_nonkeys");
        return 0;
    }
    try {
        (void)Full{}.execute(db.view(),[](auto const&){throw 7;});
        require(false);
    } catch(int value) {require(value==7);}
    require(!db.get_table<"t">().has_readers() && !db.get_table<"u">().has_readers() && !db.get_table<"v">().has_readers());
    allocation_probe::scope allocations;
    std::size_t count{};
    require(Full{}.execute(db.view(),[&](auto const& row) {
        ++count;if(row.uid==20)require(row.n==2);if(row.vid==200)require(row.n==3);
        require(db.get_table<"t">().has_readers() && db.get_table<"u">().has_readers() && db.get_table<"v">().has_readers());
    }));require(count==7);
    using Text=Q<"SELECT label FROM (t LEFT JOIN u USING(n)) LEFT JOIN v USING(n) WHERE id=1">;
    require(Text{}.execute(db.view(),[&](auto row) {
        require(db.get_table<"t">().with_key(1,[&](auto const& original){require(row.label->data()==original.label->data());}));
    }));
    using Filter=Q<"SELECT n FROM t FULL JOIN (u FULL JOIN v USING(n)) USING(n) WHERE n=$1">;
    count=0;require(Filter{}.execute(db.view(),{.p1=2},[&](auto row){require(row.n==2);++count;}));require(count==1);
    using Sorted=Q<"SELECT n FROM t FULL JOIN (u FULL JOIN v USING(n)) USING(n) ORDER BY n">;
    std::array<Sorted::workspace_type,1> small;
    auto exhausted=Sorted{}.execute(db.view(),[](auto){require(false);},small);require(!exhausted && exhausted.error()==ctdb::error::workspace_exhausted);
    using Checked=Q<"SELECT x.n FROM (SELECT n FROM t FULL JOIN u USING(n)) x LEFT JOIN v ON x.n=1/$1">;
    std::array<Checked::workspace_type,16> checked;
    auto failed=Checked{}.execute(db.view(),{.p1=0},[](auto){require(false);},checked);
    require(!failed && failed.error()==ctdb::error::division_by_zero);
    char directory[]="/dev/shm/ctdb-join-tree-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    for(auto preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,8,8,8> wal(ctdb::wal_options{.preallocate_bytes=preallocate});require(wal.create(path.data()));
        require(wal.begin());require(wal.insert<"t">({1,1,"source"}));require(wal.insert<"u">({10,1}));require(wal.insert<"v">({100,1}));require(wal.commit());
        using Insert=ctdb::sql::statement<"INSERT INTO t SELECT id+10,n,label FROM t JOIN (u JOIN v USING(n)) USING(n) RETURNING id,label",C>;
        Insert::workspace<8> work;count=0;
        require(Insert{}.execute(wal,{},work,[&](auto row){require(row.id==11 && row.label=="source");++count;}));require(count==1);
        require(wal.close());require(wal.open(path.data()));require(wal.get_table<"t">().size()==2);require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
