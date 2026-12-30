#include <ctdb/api.hpp>
#include "upstream/support.hpp"
#include "allocation_probe.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(a INTEGER,c CHAR(8),v VARCHAR(8))",32>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
template<class Query,class DB,class Visitor>void query(DB const& db,Visitor visitor) {
    std::array<typename Query::workspace_type,16> work;
    require(Query{}.execute(db.view(),visitor,work));
}
int main() {
    char directory[]="/dev/shm/ctdb-having-XXXXXX";require(::mkdtemp(directory));
    auto const wal=std::string(directory)+"/wal",snapshot=std::string(directory)+"/snapshot";
    {
        allocation_probe::scope allocations;
        ctdb::transactional_database<C,32768,16> db;
        require(db.create(wal));require(db.begin());
        require(db.insert<"t">({1,"AbC","Hi "}));require(db.insert<"t">({1,"AbC","Hi "}));
        require(db.insert<"t">({2,"ÉA",{}}));require(db.insert<"t">({3,{},{}}));require(db.commit());
        using Mixed=Q<"SELECT lower(c) AS computed,v AS borrowed FROM t">;
        static_assert(std::same_as<decltype(Mixed::result_type::borrowed),std::optional<ctdb::varchar_view>>);
        using Parameter=Q<"SELECT lower($1) AS v">;
        std::array<Parameter::workspace_type,1> parameter_work;
        require(Parameter{}.execute(db.view(),{.p1="AbC"},[](auto const& row){require(std::string_view(*row.v)=="abc");},parameter_work));
        auto const invalid=Parameter{}.execute(db.view(),{.p1=std::string_view("\xff",1)},[](auto){require(false);},parameter_work);
        require(!invalid && invalid.error()==ctdb::error::invalid_text_encoding);
        std::array<char,257> overlong;std::ranges::fill(overlong,'A');
        auto const oversized=Parameter{}.execute(db.view(),{.p1=std::string_view(overlong.data(),overlong.size())},[](auto){require(false);},parameter_work);
        require(!oversized && oversized.error()==ctdb::error::text_too_long);
        using Lower=Q<"SELECT lower(c) AS l,upper(v) AS u FROM t ORDER BY a">;
        std::array<Lower::result_type,4> retained;std::size_t count{};
        query<Lower>(db,[&](auto const& row){retained[count++]=row;});
        require(count==4);require(std::string_view(*retained[0].l)=="abc");require(std::string_view(*retained[0].u)=="HI ");
        require(std::string_view(*retained[2].l)=="Éa");require(!retained[3].l);
        query<Q<"SELECT substring(upper(lower(c)) FROM 2 FOR 1) AS v FROM t WHERE a=1">>(db,[](auto const& row){require(std::string_view(*row.v)=="B");});
        query<Q<"SELECT CAST(lower(c) AS VARCHAR(2)) AS v FROM t WHERE a=1">>(db,[](auto const& row){require(std::string_view(*row.v)=="ab");});
        query<Q<"WITH x AS (SELECT lower(c) AS v FROM t) SELECT upper(v) AS u FROM x WHERE v='abc'">>(db,[](auto const& row){require(std::string_view(*row.u)=="ABC");});
        query<Q<"SELECT lower(c) AS v,count(*) AS n FROM t GROUP BY lower(c) HAVING count(*)>1">>(db,[](auto const& row){require(std::string_view(*row.v)=="abc" && row.n==2);});
        query<Q<"SELECT min(lower(c)) AS v FROM t">>(db,[](auto const& row){require(std::string_view(*row.v)=="abc");});
        query<Q<"SELECT lower(c) AS v FROM t WHERE a=1 UNION SELECT 'abc' AS v">>(db,[](auto const& row){require(std::string_view(*row.v)=="abc");});
        query<Q<"SELECT coalesce(lower(c),'empty') AS v FROM t WHERE a=3">>(db,[](auto const& row){require(std::string_view(row.v)=="empty");});
        query<Q<"WITH x AS (SELECT lower(c) AS v FROM t) SELECT x.v FROM x JOIN t ON x.v=lower(t.c) WHERE t.a=1">>(db,[](auto const& row){require(std::string_view(*row.v)=="abc");});
        require(db.begin());require(db.insert<"t">({4,"discard","x"}));require(db.rollback());
        require(db.close());require(db.open(wal));require(db.get_table<"t">().size()==4);
        require(db.compact());require(db.close());require(db.open(wal));require(db.get_table<"t">().size()==4);
        query<Q<"SELECT count(*) AS n FROM t WHERE c='AbC'">>(db,[](auto row){require(row.n==2);});
        require(db.close());
        ctdb::persistent_database<C,16> disk,restored;
        require(disk.insert<"t">({1,"copy","v"}));require(disk.insert<"t">({1,"copy","v"}));
        require(disk.checkpoint(snapshot));require(restored.restore(snapshot));require(restored.get_table<"t">().size()==2);
        ctdb::database<C,1> small;require(small.insert<"t">({1,"x","y"}));
        auto const full=small.insert<"t">({1,"x","y"});require(!full && full.error()==ctdb::error::capacity);
        require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    }
    require(::unlink(wal.c_str())==0);require(::unlink(snapshot.c_str())==0);require(::rmdir(directory)==0);
}
