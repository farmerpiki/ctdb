#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,label TEXT)",32>;
using U=ctdb::sql::create_table<"CREATE TABLE u(id INTEGER PRIMARY KEY)">;
using C=ctdb::sql::catalog<T,U>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Params=Q<"WITH a(x) AS (SELECT $2::integer), b AS (SELECT x+$1 AS x FROM a) SELECT x FROM b WHERE x>$3">;
static_assert(Params::parameter_count==3);
static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<std::int32_t>>);
static_assert(Params::node_kind==ctdb::sql::query_node_kind::with);
using Borrowed=Q<"WITH dead AS (TABLE u), q AS (TABLE t) SELECT label FROM q ORDER BY id">;
static_assert(Borrowed::read_tables[0] && !Borrowed::read_tables[1]);
using Unused=Q<"WITH q AS (SELECT 1/$1 AS x) SELECT 7 AS x">;
struct counted_rows {
    using row_type=T::row_type;
    std::size_t& visits;
    template<class F>void read_scope(F&& f) const {std::invoke(f);}
    template<class F>bool for_each_while(F&& f) const {
        for(std::int32_t id=1;id<=2;++id) {
            ++visits;
            if(!std::invoke(f,row_type{.id=id,.label="borrowed"}))return false;
        }
        return true;
    }
};
int main(int argc,char** argv) {
    ctdb::database<C,4,2> db;
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        auto check=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE ordered_{}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {
                using Query=Q<SQL>;std::array<typename Query::workspace_type,32> work;
                require(Query{}.execute(db.view(),[](auto const& row) {
                    bool first=true;
                    template for(constexpr auto m:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
                        if(!first)std::print("|");
                        first=false;
                        auto const& value=row.[:m:];
                        if(ctdb::detail::present(value))std::print("{}",ctdb::detail::unbox(value));
                    }
                    std::println();
                },work));
            }
        };
        check.template operator()<R"sql(WITH q(x,y) AS (SELECT 1,2) SELECT * FROM q)sql">("basic");
        check.template operator()<R"sql(WITH q(x,y) AS (SELECT 1,2) SELECT * FROM q,q AS q2)sql">("reused");
        check.template operator()<R"sql(WITH a(x) AS (VALUES(1),(2)), b AS (SELECT x+10 AS y FROM a), c AS (SELECT y*2 AS z FROM b) SELECT z FROM c ORDER BY z)sql">("chain");
        check.template operator()<R"sql(WITH a AS (WITH b(x) AS (VALUES(1),(2)) SELECT x FROM b) SELECT * FROM a ORDER BY x)sql">("nested");
        check.template operator()<R"sql(WITH q(x) AS (SELECT 1), r AS (WITH q(x) AS (SELECT 2) SELECT x FROM q) SELECT q.x,r.x FROM q CROSS JOIN r)sql">("shadow");
        check.template operator()<R"sql(WITH q(x) AS (SELECT 1), r AS (WITH q AS (SELECT x+1 AS x FROM q) SELECT x FROM q) SELECT * FROM r)sql">("prior_scope");
        check.template operator()<R"sql(WITH q(x) AS (SELECT 3) SELECT * FROM (WITH r AS (SELECT x+1 AS x FROM q) SELECT x FROM r) s)sql">("outer_visible");
        check.template operator()<R"sql(WITH q(x) AS (VALUES(1),(2)) SELECT * FROM q UNION ALL SELECT * FROM q ORDER BY x)sql">("union_scope");
        check.template operator()<R"sql(WITH outermost(x) AS (SELECT 1 UNION (WITH innermost AS (SELECT 2) SELECT * FROM innermost UNION SELECT 3)) SELECT * FROM outermost ORDER BY 1)sql">("union_operand");
        check.template operator()<R"sql(SELECT * FROM (WITH q(x) AS (VALUES(1),(2)) SELECT x FROM q) s WHERE x>1)sql">("derived");
        check.template operator()<R"sql(WITH a(x) AS (VALUES(1),(2)), b(y) AS (VALUES(2),(3)) SELECT x,y FROM a JOIN b ON x=y)sql">("cte_join");
        check.template operator()<R"sql(WITH a(x) AS (VALUES(1),(2)), b(y) AS (VALUES(2)) SELECT x,y FROM a LEFT JOIN b ON x=y ORDER BY x)sql">("cte_left");
        check.template operator()<R"sql(WITH q(x) AS (VALUES(1),(1),(2)) SELECT x,count(*) FROM q GROUP BY x ORDER BY x)sql">("aggregate");
        check.template operator()<R"sql(WITH q AS (SELECT sum(x) AS n FROM (VALUES(1),(2)) v(x)) SELECT n FROM q)sql">("aggregate_cte");
        check.template operator()<R"sql(WITH q(x) AS (VALUES(1),(1),(2)) SELECT DISTINCT x FROM q ORDER BY x)sql">("distinct");
        check.template operator()<R"sql(WITH q(x) AS (VALUES(3),(1),(2) ORDER BY 1 FETCH FIRST 2 ROWS ONLY) SELECT x FROM q ORDER BY x DESC)sql">("limit");
        check.template operator()<R"sql(WITH q AS (SELECT 1/0 AS x) SELECT 1)sql">("unused");
        check.template operator()<R"sql(WITH a AS (SELECT 1/0 AS x), b AS (SELECT x FROM a) SELECT 1)sql">("unused_chain");
        check.template operator()<R"sql(WITH q(x) AS (SELECT 1 WHERE false) SELECT count(*) FROM q)sql">("empty");
        check.template operator()<R"sql(WITH q(x) AS (VALUES(1),(2)) TABLE q ORDER BY x)sql">("table");
        check.template operator()<R"sql(WITH unused AS (SELECT 1/0) VALUES(3),(2) ORDER BY 1)sql">("values_body");
        check.template operator()<R"sql(WITH q(x) AS (SELECT 1) SELECT * FROM ((SELECT x FROM q)) s)sql">("parens");
        check.template operator()<R"sql(WITH q(x) AS (VALUES(NULL::integer),(1)) SELECT * FROM q ORDER BY 1)sql">("nulls");
        check.template operator()<R"sql(WITH q(x) AS (SELECT 1 AS a,2 AS b) SELECT x,b FROM q)sql">("partial_alias");
        check.template operator()<R"sql(WITH q AS (SELECT 1 AS union UNION ALL SELECT 2) SELECT q.union FROM q ORDER BY q.union)sql">("keyword_attribute");
        check.template operator()<R"sql((WITH unused AS (SELECT 9) SELECT NULL AS x) UNION SELECT 1 ORDER BY 1)sql">("null_context");
        check.template operator()<R"sql((WITH unused AS (SELECT 9) SELECT '2' AS x) UNION SELECT 1 ORDER BY 1)sql">("text_context");
        check.template operator()<R"sql(SELECT NULL AS x FROM (SELECT 1) s UNION SELECT 1 ORDER BY 1)sql">("derived_null_context");
        check.template operator()<R"sql(WITH q AS (SELECT 1/0) SELECT 9 FROM q GROUP BY ())sql">("empty_group");
        check.template operator()<R"sql(WITH q(x) AS (VALUES(1),(2)) (WITH r AS (TABLE q) TABLE r) INTERSECT VALUES(2))sql">("nested_intersect");
        return 0;
    }
    require(db.insert<"t">({.id=1,.label="one"}));
    require(db.insert<"t">({.id=2,.label="two"}));
    require(db.insert<"u">({.id=1}));
    allocation_probe::scope allocations;
    std::array<Params::workspace_type,4> params_work;
    unsigned rows{};
    require(Params{}.execute(db.view(),{.p1=2,.p2=1,.p3=0},[&](auto row){require(row.x==3);++rows;},params_work));require(rows==1);
    require(Unused{}.execute(db.view(),{.p1=0},[](auto row){require(row.x==7);}));
    using Zero=Q<"WITH q AS (SELECT 1/$1 AS x) SELECT * FROM q LIMIT 0">;
    require(Zero{}.execute(db.view(),{.p1=0},[](auto){require(false);}));
    using Used=Q<"WITH q AS (SELECT 1/$1 AS x) SELECT * FROM q">;
    std::array<Used::workspace_type,4> used;
    auto const failed=Used{}.execute(db.view(),{.p1=0},[](auto){require(false);},used);
    require(!failed && failed.error()==ctdb::error::division_by_zero);
    std::array<Borrowed::workspace_type,4> borrowed;rows=0;
    require(Borrowed{}.execute(db.view(),[&](auto row) {
        require(db.get_table<"t">().with_key(++rows,[&](auto original){require(row.label->data()==original.label->data());}));
        require(!db.erase<"t">(1));
        require(!db.get_table<"u">().has_readers());
    },borrowed));require(rows==2);
    using Self=Q<"WITH t AS (SELECT id+10 AS id FROM t) SELECT id FROM t ORDER BY id">;
    std::array<Self::workspace_type,4> self;rows=0;
    require(Self{}.execute(db.view(),[&](auto row){require(row.id==static_cast<int>(11+rows++));},self));require(rows==2);
    using Twice=Q<"WITH q AS (SELECT id FROM t) SELECT a.id,b.id FROM q a CROSS JOIN q b ORDER BY a.id,b.id">;
    std::size_t visits{};counted_rows counted{visits};
    std::array<Twice::workspace_type,4> twice;rows=0;
    require(Twice{}.execute(ctdb::sql::bind<C>(counted,db.get_table<"u">()),[&](auto){++rows;},twice));
    require(visits==2 && rows==4);
    using Small=Q<"WITH q AS (TABLE t) SELECT * FROM q">;
    std::array<Small::workspace_type,1> small;
    static_assert(!Small::needs_workspace);
    rows=0;require(Small{}.execute(db.view(),[&](auto){++rows;},small));require(rows==2);
    require(db.erase<"t">(2)); // All borrowed read guards unwound on failure.
    char directory[]="/dev/shm/ctdb-with-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data"}));
    for(auto const preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,4,2> wal(ctdb::wal_options{.preallocate_bytes=preallocate});require(wal.create(path.data()));
        using Insert=ctdb::sql::statement<"INSERT INTO t(id,label) WITH q(id,label) AS (VALUES(1,'one'),(2,'two')) TABLE q RETURNING id",C>;
        Insert::workspace<4> insert;rows=0;
        require(Insert{}.execute(wal,{},insert,[&](auto){++rows;}));require(rows==2);
        using Read=ctdb::sql::statement<"WITH unused AS (SELECT 1/0), t AS (SELECT id FROM t) SELECT id FROM t ORDER BY id",C>;
        Read::workspace<4> read;rows=0;
        require(Read{}.execute(wal,{},read,[&](auto row){require(row.id==static_cast<int>(++rows));}));require(rows==2);
        using Bad=ctdb::sql::statement<"WITH i AS (INSERT INTO t(id) VALUES(3) RETURNING id) SELECT * FROM (WITH q AS (SELECT 1/$1 AS x) SELECT * FROM q) s",C>;
        Bad::workspace<4> bad;
        auto const rejected=Bad{}.execute(wal,{.p1=0},bad,[](auto){require(false);});
        require(!rejected && rejected.error().record==ctdb::error::division_by_zero);
        require(wal.get_table<"t">().size()==2);
        using ShadowInsert=ctdb::sql::statement<"WITH t(id) AS (SELECT 3) INSERT INTO t(id) TABLE t RETURNING id",C>;
        ShadowInsert::workspace<4> shadow;
        require(ShadowInsert{}.execute(wal,{},shadow,[](auto row){require(row.id==3);}));
        using ShadowUpdate=ctdb::sql::statement<"WITH t(id) AS (SELECT 999) UPDATE t SET label='updated' WHERE id=3 RETURNING id,label",C>;
        ShadowUpdate::workspace<4> update;
        require(ShadowUpdate{}.execute(wal,{},update,[](auto row){require(row.id==3 && row.label=="updated");}));
        using ShadowDelete=ctdb::sql::statement<"WITH t(id) AS (SELECT 999) DELETE FROM t WHERE id=2 RETURNING id",C>;
        ShadowDelete::workspace<4> erase;
        require(ShadowDelete{}.execute(wal,{},erase,[](auto row){require(row.id==2);}));
        require(wal.get_table<"t">().size()==2);
        using From=ctdb::sql::statement<"WITH t(id,label) AS (VALUES(3,'cte')) UPDATE t AS d SET label=s.label FROM t AS s WHERE d.id=s.id RETURNING d.id,s.label",C>;
        From::workspace<4> from;
        require(From{}.execute(wal,{},from,[](auto row){require(row.id==3 && row.label=="cte");}));
        using Using=ctdb::sql::statement<"WITH t(id) AS (SELECT 1) DELETE FROM t AS d USING t AS s WHERE d.id=s.id RETURNING d.id,s.id",C>;
        Using::workspace<4> using_work;
        require(Using{}.execute(wal,{},using_work,[](auto row){require(ctdb::sql::get<0>(row)==1 && ctdb::sql::get<1>(row)==1);}));
        require(wal.close());require(wal.open(path.data()));require(wal.get_table<"t">().size()==1);require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
