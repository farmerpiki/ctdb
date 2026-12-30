#include <ctdb/storage_api.hpp>
#include "upstream/support.hpp"
#include "allocation_probe.hpp"

using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,g INTEGER NOT NULL,v TEXT,delimiter TEXT)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
struct Small:C {static constexpr std::size_t computed_array_elements=2,computed_text_bytes=5;};

template<class Catalog,ctdb::sql::fixed_string SQL>void expect_error(auto const& db,ctdb::error error) {
    using Query=ctdb::sql::query<SQL,Catalog>;
    std::array<typename Query::workspace_type,8> work;unsigned rows{};
    auto const result=Query{}.execute(db.view(),[&](auto const&){++rows;},work);
    require(!result && result.error()==error && !rows);
}
#include "collection_matrix.inc"
int main(int argc,char** argv) {
    ctdb::database<C,8> db;
    require(db.insert<"t">({1,1,"a","-"}));require(db.insert<"t">({2,1,{},":"}));
    require(db.insert<"t">({3,1,"b",{}}));require(db.insert<"t">({4,2,"c","|"}));
    require(db.insert<"t">({5,2,"d","!"}));
    if(argc==2){require(std::string_view(argv[1])=="--collection-matrix");collection_matrix(db);return 0;}
    require(argc==1);
    ctdb::database<Small,8> small;
    db.get_table<"t">().for_each([&](auto const& row){require(small.insert<"t">(row));});
    allocation_probe::scope allocations;
    {
        ctdb::array_value<std::string_view,4,32> value;
        require(value.append(std::optional<std::string_view>("hello")));require(value.append(std::nullopt));
        auto copy=value;require(copy.append(copy));require(copy.size()==4 && copy[0]=="hello" && !copy[1] && copy[2]=="hello");
        value={};require(copy[0]=="hello");
    }
    require(Q<"SELECT ARRAY[1,NULL,3] AS a,ARRAY[]::text[] AS b,NULL::int[] AS c">{}.execute(db.view(),[](auto const& row){require(row.a.size()==3 && row.a[0]==1 && !row.a[1] && row.a[2]==3 && row.b.empty() && !row.c);}));
    require(Q<"SELECT format('%s/%s/%s',VARIADIC ARRAY[true,NULL,false]::text[]) AS v">{}.execute(db.view(),[](auto const& row){require(row.v=="true//false");}));
    require(Q<"SELECT format('%2$*1$s',VARIADIC ARRAY['5','é']) AS v">{}.execute(db.view(),[](auto const& row){require(row.v=="    é");}));
    require(Q<"SELECT concat(VARIADIC ARRAY['a',NULL,'b']) AS a,concat_ws('-',VARIADIC NULL::text[]) AS b,concat(VARIADIC NULL::text[]) AS c">{}.execute(db.view(),[](auto const& row){require(row.a=="ab" && !row.b && !row.c);}));
    require(Q<"SELECT ARRAY[1,2.5] AS a">{}.execute(db.view(),[](auto const& row){require(row.a.size()==2 && std::string_view(*ctdb::detail::scalar_text_value(*row.a[0]))=="1" && std::string_view(*ctdb::detail::scalar_text_value(*row.a[1]))=="2.5");}));
    require(Q<"SELECT ARRAY['NULL','',E'a\\\\b','a,b',NULL]::text AS v">{}.execute(db.view(),[](auto const& row){require(row.v==R"({"NULL","","a\\b","a,b",NULL})");}));
    require(Q<"SELECT array_agg(v) AS a,string_agg(v,delimiter) AS s FROM t">{}.execute(db.view(),[](auto const& row){require(row.a && row.a->size()==5 && (*row.a)[0]=="a" && !(*row.a)[1] && (*row.a)[4]=="d" && row.s=="ab|c!d");}));
    require(Q<"SELECT array_agg(v) FILTER(WHERE false) AS a,string_agg(v,delimiter) FILTER(WHERE false) AS s FROM t">{}.execute(db.view(),[](auto const& row){require(!row.a && !row.s);}));
    using Group=Q<"SELECT g,array_agg(v) AS a,string_agg(v,delimiter) AS s FROM t GROUP BY g ORDER BY g">;
    std::array<Group::workspace_type,8> work;unsigned groups{};
    require(Group{}.execute(db.view(),[&](auto const& row){++groups;require(row.a);if(row.g==1)require(row.a->size()==3 && row.s=="ab");else require(row.g==2 && row.a->size()==2 && row.s=="c!d");},work));require(groups==2);
    using Computed=Q<"SELECT g,string_agg(v,concat(delimiter,'!')) AS s FROM t GROUP BY g ORDER BY g">;
    std::array<Computed::workspace_type,8> computed;
    require(Computed{}.execute(db.view(),[](auto const& row){require(row.s==(row.g==1?"a!b":"c!!d"));},computed));
    require(Q<"SELECT format(string_agg('%s',','),VARIADIC array_agg(id)) AS v FROM t">{}.execute(db.view(),[](auto const& row){require(row.v=="1,2,3,4,5");}));
    require(Q<"SELECT format('%s',VARIADIC array_agg(v)) AS v FROM t WHERE id=1">{}.execute(db.view(),[](auto const& row){require(row.v=="a");}));
    using Mixed=Q<"SELECT g,string_agg(v,delimiter) AS s,count(DISTINCT v) AS n FROM t GROUP BY g ORDER BY g">;
    std::array<Mixed::workspace_type,8> mixed;
    require(Mixed{}.execute(db.view(),[](auto const& row){require(row.n==2 && row.s==(row.g==1?"ab":"c!d"));},mixed));
    require(Q<"SELECT format('%s',VARIADIC coalesce(array_agg(id),ARRAY[99])) AS v FROM t WHERE false">{}.execute(db.view(),[](auto const& row){require(row.v=="99");}));
    using Staged=Q<"WITH a AS (SELECT array_agg(id) AS ids FROM t) SELECT format('%s/%s',VARIADIC ids) AS v FROM a">;
    std::array<Staged::workspace_type,8> staged;
    require(Staged{}.execute(db.view(),[](auto const& row){require(row.v=="1/2");},staged));
    expect_error<Small,"SELECT array_agg(id) FROM t">(small,ctdb::error::workspace_exhausted);
    expect_error<Small,"SELECT string_agg(v,'--') FROM t">(small,ctdb::error::text_too_long);
    expect_error<Small,"SELECT g,array_agg(id) FROM t GROUP BY g">(small,ctdb::error::workspace_exhausted);
    expect_error<C,"SELECT format('%s',VARIADIC NULL::int[])">(db,ctdb::error::invalid_parameter);
    require(Q<"SELECT to_date('20100309','YYYYMMDD') AS v,to_date('2024-02-29','YYYY-MM-DD') AS leap">{}.execute(db.view(),[](auto const& row){require(row.v==*ctdb::make_date(2010,3,9) && row.leap==*ctdb::make_date(2024,2,29));}));
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    allocation_probe::enabled=false;
    char directory[]="/dev/shm/ctdb-collection-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    for(bool preallocated:{false,true}) {
        ctdb::transactional_database<C,16384,8> wal(ctdb::wal_options{.preallocate_bytes=preallocated?65536ul:0ul});
        require(wal.create(path.data()));require(wal.begin());
        db.get_table<"t">().for_each([&](auto const& row){require(wal.insert<"t">(row));});require(wal.commit());
        using Bad=ctdb::sql::statement<"UPDATE t SET v=format('%I',VARIADIC ARRAY[v]) RETURNING v",C>;
        Bad::workspace<8> bad;
        auto const failed=Bad{}.execute(wal,{},bad,[](auto const&){require(false);});require(!failed && failed.error().record==ctdb::error::null_value_not_allowed);
        require(wal.get_table<"t">().with_key(1,[](auto const& row){require(row.v=="a");}));
        using Good=ctdb::sql::statement<"UPDATE t SET v=concat_ws('',VARIADIC ARRAY[v,'!']) RETURNING v",C>;
        Good::workspace<8> good;unsigned changed{};
        {allocation_probe::scope scoped;
            require(Good{}.execute(wal,{},good,[&](auto const&){++changed;}));require(changed==5);
            require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
        require(wal.compact());require(wal.close());require(wal.open(path.data()));
        require(wal.get_table<"t">().with_key(1,[](auto const& row){require(row.v=="a!");}));
        require(wal.get_table<"t">().with_key(2,[](auto const& row){require(row.v=="!");}));
        require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
}
