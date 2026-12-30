#include <ctdb/api.hpp>
#include "join_fixture.hpp"
#include "allocation_probe.hpp"
using namespace join_fixture;
using Aliased=Q<"SELECT j.key,j.label FROM (t FULL JOIN u USING(n)) AS j(key,id,label,uid)">;
static_assert(!Aliased::needs_workspace);
static_assert(std::same_as<decltype(Aliased::result_type::key),std::optional<std::int32_t>>);
using AliasedLookup=Q<"SELECT x.name FROM t x(key,n,name) WHERE x.key=$1">;
static_assert(AliasedLookup::uses_primary_key_lookup);
using AliasedJoin=Q<"SELECT j.id FROM (t JOIN u ON t.id=u.uid) j">;
static_assert(AliasedJoin::uses_primary_key_join);
int main(int argc,char** argv) {
    ctdb::database<C,8,8,8> db;seed(db);
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        if(script)seed_sql();
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name){join_fixture::compare<SQL>(db,script,name);};
        compare.template operator()<"SELECT * FROM t AS x(key,value,name)">("table_columns");
        compare.template operator()<"SELECT x.*,x.key FROM t x(key)">("partial_columns");
        compare.template operator()<"SELECT * FROM (t CROSS JOIN u) j">("duplicate_labels");
        compare.template operator()<"SELECT j.a,j.d FROM (t CROSS JOIN u) AS j(a,b,c,d,e) WHERE j.b=j.e">("cross_alias");
        compare.template operator()<"SELECT * FROM (t FULL JOIN u USING(n)) j">("full_merged");
        compare.template operator()<"SELECT j.key,j.label FROM (t FULL JOIN u USING(n)) AS j(key,id,label,uid)">("full_renamed");
        compare.template operator()<"SELECT j.*,v.* FROM (t LEFT JOIN u USING(n)) j JOIN v ON j.n=v.n">("on_alias");
        compare.template operator()<"SELECT * FROM (t FULL JOIN u USING(n)) j FULL JOIN v USING(n)">("later_using");
        compare.template operator()<"SELECT * FROM (t FULL JOIN u USING(n)) j NATURAL FULL JOIN v">("later_natural");
        compare.template operator()<"SELECT * FROM ((t FULL JOIN u USING(n)) j(key,id,label,uid) FULL JOIN v ON j.key=v.n) k(e)">("nested_rename");
        compare.template operator()<"SELECT x.id,y.uid FROM (t a JOIN u b USING(n)) x JOIN (t a JOIN u b USING(n)) y ON x.id=y.id">("hidden_alias_reuse");
        compare.template operator()<"SELECT j.n,count(*) FROM (t FULL JOIN u USING(n)) j GROUP BY j.n HAVING count(*)>0 ORDER BY j.n">("group_alias");
        compare.template operator()<"SELECT j.id AS n FROM (t JOIN u USING(n)) j ORDER BY n DESC">("output_precedence");
        compare.template operator()<"SELECT * FROM ((SELECT * FROM t) a LEFT JOIN (TABLE u) b USING(n)) j">("derived_alias");
        compare.template operator()<"WITH x AS (SELECT * FROM (t FULL JOIN u USING(n)) j) TABLE x">("cte_alias");
        compare.template operator()<"SELECT j.n FROM (t FULL JOIN u USING(n)) j UNION SELECT n FROM v">("set_alias");
        compare.template operator()<"SELECT j.* FROM t LEFT JOIN (u FULL JOIN v USING(n)) j(key,uid,vid) ON t.n=j.key">("parenthesized_table");
        compare.template operator()<"SELECT count(*) FROM (t a JOIN t b ON a.id=b.id JOIN t c ON b.id=c.id JOIN t d ON c.id=d.id JOIN t e ON d.id=e.id JOIN t f ON e.id=f.id JOIN t g ON f.id=g.id JOIN t h ON g.id=h.id) j">("eight_source_scope");
        return 0;
    }
    allocation_probe::scope allocations;
    unsigned count{};
    using Text=Q<"SELECT j.name FROM (t LEFT JOIN u USING(n)) j(key,id,name,uid) WHERE j.id=$1">;
    require(Text{}.execute(db.view(),{.p1=1},[&](auto row) {
        require(db.get_table<"t">().with_key(1,[&](auto original){require(row.name->data()==original.label->data());}));
        ++count;
    }));require(count==1);
    require(Aliased{}.execute(db.view(),[](auto const&){}));
    char directory[]="/dev/shm/ctdb-join-alias-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    for(auto preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,8,8,8> wal(ctdb::wal_options{.preallocate_bytes=preallocate});
        require(wal.create(path.data()));require(wal.begin());
        require(wal.insert<"t">({1,1,"source"}));require(wal.insert<"u">({10,1}));require(wal.commit());
        using Insert=ctdb::sql::statement<"INSERT INTO t SELECT j.id+10,j.key,j.name FROM (t JOIN u USING(n)) j(key,id,name,uid) RETURNING id,label",C>;
        Insert::workspace<8> work;count=0;
        require(Insert{}.execute(wal,{},work,[&](auto row){require(row.id==11 && row.label=="source");++count;}));
        require(count==1);require(wal.close());require(wal.open(path.data()));
        require(wal.get_table<"t">().with_key(11,[](auto row){require(row.label=="source");}));
        require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
