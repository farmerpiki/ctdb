#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER,label TEXT)",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
using Parameters=Q<"SELECT $2::integer AS n UNION ALL SELECT $1::integer ORDER BY n OFFSET $3 ROWS FETCH FIRST $4 ROWS ONLY">;
static_assert(std::same_as<decltype(Parameters::parameters::p1),std::optional<std::int32_t>>);
static_assert(std::same_as<decltype(Parameters::parameters::p3),std::optional<std::int64_t>>);
static_assert(std::same_as<decltype(Q<"SELECT 1::smallint AS n UNION SELECT 2::bigint">::result_type::n),std::int64_t>);
static_assert(std::same_as<decltype(Q<"SELECT NULL AS n UNION SELECT 2">::result_type::n),std::optional<std::int32_t>>);
template<class Query>concept exposes_leaf_plan=requires {Query::plan;};
static_assert(!exposes_leaf_plan<Parameters>);
static_assert(Parameters::node_kind==ctdb::sql::query_node_kind::set);
static_assert(std::tuple_size_v<Parameters::input_nodes> == 2);
static_assert(!Parameters::contains_aggregates);
static_assert(Q<"SELECT sum(n) FROM t UNION SELECT 1">::contains_aggregates);
static_assert(Q<"SELECT n FROM (SELECT sum(n) AS n FROM t) s">::contains_aggregates);
struct counted_source {
    using row_type=T::row_type;
    std::size_t& visited;
    template<class F>void read_scope(F&& f) const {std::invoke(f);}
    template<class F>bool for_each_while(F&& f) const {
        for(std::int32_t id=1;id<=100;++id) {
            ++visited;
            if(!std::invoke(f,row_type{.id=id,.n={},.label={}}))return false;
        }
        return true;
    }
};
void composition_contracts() {
    namespace d=ctdb::sql::detail;
    using Scan=Q<"SELECT id FROM t UNION ALL SELECT id FROM t">;
    std::size_t visited{},published{};
    counted_source source{visited};
    auto const db=ctdb::sql::bind<C>(source);
    auto exhausted=[&]<class Query> {
        visited=0;
        std::array<typename Query::workspace_type,1> work;
        auto const result=Query{}.execute(db,[&](auto const&){++published;},work);
        require(!result && result.error()==ctdb::error::workspace_exhausted);
        require(visited==2 && published==0);
    };
    exhausted.template operator()<Q<"SELECT id FROM t UNION SELECT id FROM t">>();
    visited=0;published=0;
    require(Scan{}.execute(db,[&](auto const&){++published;}));
    require(visited==200 && published==200);
    visited=0;published=0;
    require(Scan{}.execute(db,d::stopping_sink{[&](auto const&){++published;return false;}}));
    require(visited==1 && published==1);
    visited=0;published=0;
    require(Q<"SELECT * FROM (SELECT id FROM t) s LIMIT 1">{}.execute(db,[&](auto const&){++published;}));
    require(visited==1 && published==1);
    published=0;
    visited=0;
    require(Q<"SELECT id FROM t">{}.execute(db,[&](auto const&){++published;return false;}));
    require(published==100 && visited==100); // Public callback results stay ignored.
    visited=0;published=0;
    require(Q<"SELECT id FROM t">{}.execute(db,d::stopping_sink{[&](auto const&){++published;return false;}}));
    require(published==1 && visited==1);
    using Buffered=Q<"SELECT id FROM t UNION SELECT id FROM t">;
    std::array<Buffered::workspace_type,1> work;
    auto const view=d::workspace_member(work,&Buffered::workspace_type::value);
    static_assert(std::ranges::random_access_range<decltype(view)>);
    static_assert(std::ranges::sized_range<decltype(view)>);
    (*view.begin()).right=true; // A const view retains mutable borrowed elements.
    require(work[0].value.right && view.first(1).size()==1);
    struct incomparable {};
    std::array<incomparable,2> opaque;
    require(Scan::combine(std::span(opaque))==2); // UNION ALL never instantiates a comparator.
}
int main(int argc,char** argv) {
    ctdb::database<C,8> db;
    if(argc==2) {
        bool const script=std::string_view(argv[1])=="--postgres-script";
        auto compare=[&]<ctdb::sql::fixed_string SQL>(char const* name) {
            std::println("{}CASE ordered_{}",script?"\\echo ":"",name);
            if(script)std::println("{};",SQL.view());
            else {
                using Query=Q<SQL>;std::array<typename Query::workspace_type,32> work;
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
                            else if constexpr(std::same_as<V,ctdb::character_view> || std::same_as<V,ctdb::varchar_view>)std::print("{}",v.raw());
                            else std::print("{}",v);
                        }
                    }
                    std::putchar('\n');
                },work));
            }
        };
        compare.template operator()<R"sql(SELECT 2 AS n UNION SELECT 1 ORDER BY n)sql">("union");
        compare.template operator()<R"sql(SELECT 1 AS n UNION SELECT 1)sql">("union_duplicates");
        compare.template operator()<R"sql(SELECT 1 AS n UNION ALL SELECT 1)sql">("union_all");
        compare.template operator()<R"sql(VALUES(1),(1) UNION DISTINCT VALUES(1),(2) ORDER BY 1)sql">("explicit_distinct");
        compare.template operator()<R"sql(VALUES(1),(1),(2),(NULL) INTERSECT VALUES(1),(1),(NULL) ORDER BY 1)sql">("intersect");
        compare.template operator()<R"sql(VALUES(1),(1),(2),(NULL),(NULL) INTERSECT ALL VALUES(1),(1),(1),(NULL) ORDER BY 1)sql">("intersect_all");
        compare.template operator()<R"sql(VALUES(1),(1),(2),(NULL) EXCEPT VALUES(1),(NULL) ORDER BY 1)sql">("except");
        compare.template operator()<R"sql(VALUES(1),(1),(1),(2),(NULL),(NULL) EXCEPT ALL VALUES(1),(NULL) ORDER BY 1)sql">("except_all");
        compare.template operator()<R"sql(SELECT 1 WHERE false EXCEPT ALL VALUES(1))sql">("empty_left");
        compare.template operator()<R"sql(VALUES(1),(1) EXCEPT ALL SELECT 1 WHERE false)sql">("empty_right");
        compare.template operator()<R"sql(VALUES(1),(1) INTERSECT ALL SELECT 1 WHERE false)sql">("empty_intersect");
        compare.template operator()<R"sql(SELECT 1 AS n UNION SELECT 2 INTERSECT SELECT 2 ORDER BY n)sql">("precedence");
        compare.template operator()<R"sql(VALUES(1),(2) EXCEPT VALUES(2) UNION VALUES(3) ORDER BY 1)sql">("precedence_except");
        compare.template operator()<R"sql(VALUES(1),(2) EXCEPT VALUES(2) EXCEPT VALUES(1))sql">("left_associative");
        compare.template operator()<R"sql(SELECT 1 AS n UNION SELECT 2 UNION ALL SELECT 2 ORDER BY 1)sql">("mixed_duplicates");
        compare.template operator()<R"sql((SELECT 1 AS n UNION SELECT 2) INTERSECT SELECT 2)sql">("grouping");
        compare.template operator()<R"sql((VALUES(3),(1),(2) ORDER BY 1 FETCH FIRST 2 ROWS ONLY) UNION ALL SELECT 9 ORDER BY 1)sql">("grouped_order");
        compare.template operator()<R"sql((SELECT 2 AS n UNION SELECT 1) ORDER BY n DESC FETCH FIRST 1 ROW ONLY)sql">("grouped_tail");
        compare.template operator()<R"sql(((SELECT 1 AS n UNION SELECT 2)) ORDER BY n)sql">("nested_parens");
        compare.template operator()<R"sql(VALUES(1,2),(1,3),(1,2) INTERSECT ALL VALUES(1,2),(1,2),(2,3) ORDER BY 1,2)sql">("multicolumn");
        compare.template operator()<R"sql(VALUES(1,NULL),(NULL,1),(NULL,NULL) UNION VALUES(1,NULL::integer),(NULL,NULL) ORDER BY 1,2)sql">("null_tuple");
        compare.template operator()<R"sql(SELECT 1::smallint AS n UNION SELECT 2147483648::bigint ORDER BY n)sql">("small_big");
        compare.template operator()<R"sql(SELECT NULL AS n UNION SELECT 2 ORDER BY n)sql">("unknown_null");
        compare.template operator()<R"sql(SELECT '2' AS n UNION SELECT 1 ORDER BY n)sql">("unknown_integer");
        compare.template operator()<R"sql(SELECT 'yes' AS n UNION SELECT false ORDER BY n)sql">("unknown_boolean");
        compare.template operator()<R"sql(SELECT 'z' AS n UNION SELECT 'a' ORDER BY n)sql">("unknown_text");
        compare.template operator()<R"sql(SELECT NULL AS n UNION SELECT NULL)sql">("all_null");
        compare.template operator()<R"sql(SELECT true AS n UNION SELECT NULL ORDER BY n)sql">("boolean_null");
        compare.template operator()<R"sql(SELECT 'a'::varchar AS n UNION SELECT 'b'::varchar ORDER BY n)sql">("varchar");
        compare.template operator()<R"sql(SELECT '\x01'::bytea AS n UNION SELECT '\x02'::bytea ORDER BY n)sql">("bytea");
        compare.template operator()<R"sql(SELECT '\x0001' AS n UNION SELECT '\x0002'::bytea ORDER BY n)sql">("unknown_bytea");
        compare.template operator()<R"sql(SELECT sum(x) AS n FROM (VALUES(9223372036854775807::bigint),(1::bigint)) v(x) UNION SELECT 1 ORDER BY n)sql">("numeric");
        compare.template operator()<R"sql(SELECT 1 AS left_name UNION SELECT 2 AS right_name ORDER BY left_name)sql">("aliases");
        compare.template operator()<R"sql(SELECT n,count(*) FROM (SELECT 1 AS n UNION ALL SELECT 1 UNION ALL SELECT 2) s GROUP BY n ORDER BY n)sql">("derived");
        compare.template operator()<R"sql(SELECT * FROM (VALUES(1),(2) EXCEPT VALUES(1)) s(n))sql">("derived_values");
        compare.template operator()<R"sql(SELECT a.n,b.x FROM (SELECT 1 AS n UNION SELECT 2) a JOIN (VALUES(2,20)) b(n,x) USING(n))sql">("derived_join");
        compare.template operator()<R"sql(VALUES(1),(2),(3) UNION ALL VALUES(4),(5) ORDER BY 1 OFFSET 2 ROWS FETCH FIRST 2 ROWS ONLY)sql">("pagination");
        compare.template operator()<R"sql(VALUES(1),(2) UNION ALL VALUES(1),(2) ORDER BY 1 FETCH FIRST 1 ROW WITH TIES)sql">("ties");
        compare.template operator()<R"sql(SELECT 1 AS "class",2 AS "class" UNION SELECT 3,4 ORDER BY 1)sql">("left_names");
        compare.template operator()<R"sql((SELECT 'b' AS s UNION SELECT 'a') ORDER BY s)sql">("grouped_text");
        compare.template operator()<R"sql((SELECT NULL) UNION SELECT 1 ORDER BY 1)sql">("grouped_unknown");
        compare.template operator()<R"sql(VALUES(1),(1) INTERSECT DISTINCT VALUES(1),(1))sql">("intersect_distinct");
        compare.template operator()<R"sql(VALUES(1),(1),(2) EXCEPT DISTINCT VALUES(2))sql">("except_distinct");
        compare.template operator()<R"sql(SELECT count(*) AS n FROM (VALUES(1),(2)) v UNION ALL SELECT count(*) FROM (VALUES(1)) v ORDER BY n)sql">("branch_aggregate");
        compare.template operator()<R"sql(SELECT 1 AS union)sql">("reserved_alias_leaf");
        compare.template operator()<R"sql(SELECT 1 AS limit UNION SELECT 2 ORDER BY 1)sql">("reserved_alias_tail");
        compare.template operator()<R"sql(SELECT 1 AS union UNION ALL SELECT 2 AS except ORDER BY 1)sql">("reserved_alias_set");
        compare.template operator()<R"sql(SELECT * FROM (SELECT 1 AS union) s)sql">("reserved_alias_derived");
        compare.template operator()<R"sql(SELECT 1 AS from FROM (VALUES(1)) v)sql">("reserved_alias_from");
        return 0;
    }
    require(db.insert<"t">({.id=1,.n=2,.label="one"}));
    require(db.insert<"t">({.id=2,.n=3,.label="two"}));
    allocation_probe::scope allocations;
    composition_contracts();
    std::array<Parameters::workspace_type,16> parameters;
    unsigned count{};
    require(Parameters{}.execute(db.view(),{.p1=2,.p2=1,.p3=1,.p4=1},[&](auto row){require(row.n==2);++count;},parameters));require(count==1);
    using Borrowed=Q<"SELECT label FROM t WHERE id=1 UNION ALL SELECT label FROM t WHERE id=2">;
    std::array<Borrowed::workspace_type,8> borrowed;count=0;
    require(Borrowed{}.execute(db.view(),[&](auto row){
        require(db.get_table<"t">().with_key(++count,[&](auto original){require(row.label->data()==original.label->data());}));
        require(!db.erase<"t">(1));
    },borrowed));require(count==2);
    using Failure=Q<"SELECT 1 AS n UNION ALL SELECT 1/$1">;
    std::array<Failure::workspace_type,8> failure;
    auto failed=Failure{}.execute(db.view(),{.p1=0},[](auto){require(false);},failure);require(!failed && failed.error()==ctdb::error::division_by_zero);
    using BadLiteral=Q<"SELECT 'bad' AS n UNION SELECT 1">;
    std::array<BadLiteral::workspace_type,8> bad_literal;
    auto invalid=BadLiteral{}.execute(db.view(),[](auto){require(false);},bad_literal);require(!invalid && invalid.error()==ctdb::error::invalid_text_representation);
    using Capacity=Q<"VALUES(1),(2) UNION VALUES(3),(4)">;
    std::array<Capacity::workspace_type,3> short_work;
    auto full=Capacity{}.execute(db.view(),[](auto){require(false);},short_work);require(!full && full.error()==ctdb::error::workspace_exhausted);
    std::array<Capacity::workspace_type,4> exact;count=0;
    require(Capacity{}.execute(db.view(),[&](auto row){require(ctdb::sql::get<0>(row)==static_cast<int>(++count));},exact));require(count==4);
    using Zero=Q<"SELECT 1/$1 AS n UNION SELECT 2 FETCH FIRST 0 ROWS ONLY">;
    require(Zero{}.execute(db.view(),{.p1=0},[](auto){require(false);}));
    using Table=Q<"TABLE t UNION ALL TABLE t">;
    std::array<Table::workspace_type,8> table;count=0;
    require(Table{}.execute(db.view(),[&](auto){++count;},table));require(count==4);
    using Keywords=Q<R"sql(SELECT s."union" FROM (SELECT 1 AS "union") s UNION SELECT 2 ORDER BY 1)sql">;
    std::array<Keywords::workspace_type,8> keywords;count=0;
    require(Keywords{}.execute(db.view(),[&](auto row){require(ctdb::sql::get<0>(row)==static_cast<int>(++count));},keywords));require(count==2);
    char directory[]="/dev/shm/ctdb-sets-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data"}));
    for(auto const preallocate:{0ul,65536ul}) {
        ctdb::transactional_database<C,8192,9> wal(ctdb::wal_options{.preallocate_bytes=preallocate});require(wal.create(path.data()));
        using Insert=ctdb::sql::statement<"WITH s AS (SELECT $1::integer AS id, 'one' AS label UNION ALL SELECT 2,'two') INSERT INTO t(id,label) SELECT id,label FROM s UNION ALL SELECT 3,'three' RETURNING id",C>;
        Insert::workspace<8> work;count=0;
        require(Insert{}.execute(wal,{.p1=1},work,[&](auto row){require(row.id==static_cast<int>(++count));}));require(count==3);
        using BadInsert=ctdb::sql::statement<"INSERT INTO t(id,n) SELECT 4,1 UNION ALL SELECT 5,1/$1 RETURNING id",C>;
        BadInsert::workspace<8> bad;
        auto rejected=BadInsert{}.execute(wal,{.p1=0},bad,[](auto){require(false);});require(!rejected && rejected.error().record==ctdb::error::division_by_zero);
        require(wal.get_table<"t">().size()==3);
        using ValuesInsert=ctdb::sql::statement<"INSERT INTO t(id,label) VALUES(4,'four') UNION ALL VALUES(5,'five') RETURNING id",C>;
        ValuesInsert::workspace<8> values_work;count=0;
        require(ValuesInsert{}.execute(wal,{},values_work,[&](auto row){require(row.id==static_cast<int>(4+count++));}));require(count==2);
        using Parenthesized=ctdb::sql::statement<"INSERT INTO t(id,label) (SELECT 6,'six' UNION SELECT 7,'seven') RETURNING id",C>;
        Parenthesized::workspace<8> grouped_work;count=0;
        require(Parenthesized{}.execute(wal,{},grouped_work,[&](auto){++count;}));require(count==2);
        using Rollback=ctdb::sql::statement<"WITH i AS (INSERT INTO t(id) VALUES(8) RETURNING id) SELECT id FROM i UNION ALL SELECT 1/$1",C>;
        Rollback::workspace<8> rollback_work;
        auto rolled_back=Rollback{}.execute(wal,{.p1=0},rollback_work,[](auto){require(false);});
        require(!rolled_back && rolled_back.error().record==ctdb::error::division_by_zero);
        require(wal.get_table<"t">().size()==7);
        using ImplicitColumns=ctdb::sql::statement<"INSERT INTO t (SELECT 8,NULL::integer,'eight') RETURNING id",C>;
        ImplicitColumns::workspace<8> implicit_work;
        require(ImplicitColumns{}.execute(wal,{},implicit_work,[](auto row){require(row.id==8);}));
        using ReservedInsert=ctdb::sql::statement<"INSERT INTO t(id) SELECT 9 AS returning RETURNING id",C>;
        ReservedInsert::workspace<2> reserved_work;
        require(ReservedInsert{}.execute(wal,{},reserved_work,[](auto row){require(row.id==9);}));
        require(wal.close());require(wal.open(path.data()));require(wal.get_table<"t">().size()==9);require(wal.close());require(::unlink(path.data())==0);
    }
    require(::rmdir(directory)==0);
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
