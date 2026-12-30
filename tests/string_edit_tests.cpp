#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,n INTEGER)",32>;
struct C:ctdb::sql::catalog<T> {static constexpr std::size_t computed_text_bytes=64;};
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
struct observed:ctdb::table<T::row_type,8> {
    using base=ctdb::table<T::row_type,8>;
    mutable unsigned scans{},probes{};
    template<class F>bool for_each_while(F&& f)const {++scans;return base::for_each_while(std::forward<F>(f));}
    template<class F>bool with_key(key_type key,F&& f)const {++probes;return base::with_key(key,std::forward<F>(f));}
};
constexpr bool constexpr_editing() {
    using enum ctdb::detail::string_function;
    auto const a=ctdb::detail::edit_string<overlay,32>({.value="é界😊",.other="X",.count=2,.extent=1});
    auto const b=ctdb::detail::edit_string<reverse,32>({.value="é界😊"});
    auto const c=ctdb::detail::edit_string<repeat,32>({.value="ab",.count=5});
    return a && *a=="éX😊" && b && *b=="😊界é" && c && *c=="ababababab";
}
static_assert(constexpr_editing());
void durable_edits() {
    char directory[]="/dev/shm/ctdb-string-edits-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/data.wal"}));
    ctdb::transactional_database<C,4096,8> db;
    require(db.create(path.data()));require(db.begin());
    require(db.insert<"t">({1,"abcdef",2}));require(db.insert<"t">({2,"é界😊",3}));require(db.commit());
    using Update=ctdb::sql::statement<"UPDATE t SET v=overlay(v placing reverse('XY') from n for 1) WHERE id=1 RETURNING reverse(v) AS v",C>;
    Update::workspace<8> update;unsigned count{};
    require(Update{}.execute(db,{},update,[&](auto const& row){++count;require(row.v=="fedcXYa");}));require(count==1);
    auto const sequence=db.committed_sequence();
    // The first edit fits storage; the later one fails its destination bound.
    using Reject=ctdb::sql::statement<"UPDATE t SET v=repeat(v,n+1) RETURNING v",C>;
    Reject::workspace<8> rejected;count=0;
    auto const result=Reject{}.execute(db,{},rejected,[&](auto const&){++count;});
    require(!result && result.error().record==ctdb::error::text_too_long && count==0);
    require(db.committed_sequence()==sequence && !db.in_transaction());
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v=="aYXcdef");}));
    require(db.get_table<"t">().with_key(2,[](auto const& row){require(row.v=="é界😊");}));
    using With=ctdb::sql::statement<"WITH a AS (UPDATE t SET v=replace(v,'X','Z') WHERE id=1 RETURNING id,v) SELECT overlay(v placing 'Q' from 2 for 0) AS v FROM a",C>;
    With::workspace<8> with;count=0;
    require(With{}.execute(db,{},with,[&](auto const& row){++count;require(row.v=="aQYZcdef");}));require(count==1);
    using Insert=ctdb::sql::statement<"INSERT INTO t VALUES(3,reverse('xyz'),1),(4,lpad('é',2,'界'),1),(5,reverse(NULL),1) RETURNING id,v",C>;
    Insert::workspace<8> insert;count=0;
    require(Insert{}.execute(db,{},insert,[&](auto const& row){++count;
        if(row.id==3)require(row.v=="zyx");
        else if(row.id==4)require(row.v=="界é");
        else require(row.id==5 && !row.v);
    }));require(count==3);
    using Upsert=ctdb::sql::statement<"INSERT INTO t VALUES(3,translate('abc','a','Z'),2) ON CONFLICT(id) DO UPDATE SET v=overlay(t.v placing reverse(excluded.v) from 2 for 1),n=excluded.n RETURNING v",C>;
    Upsert::workspace<8> upsert;count=0;
    require(Upsert{}.execute(db,{},upsert,[&](auto const& row){++count;require(row.v=="zcbZx");}));require(count==1);
    using From=ctdb::sql::statement<"UPDATE t SET v=reverse(s.v) FROM t s WHERE t.id=4 AND s.id=3 RETURNING t.v AS v,s.v AS source",C>;
    From::workspace<8> from;count=0;
    require(From{}.execute(db,{},from,[&](auto const& row){++count;require(row.v=="xZbcz" && row.source=="zcbZx");}));require(count==1);
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"t">().with_key(1,[](auto const& row){require(row.v=="aYZcdef");}));
    require(db.get_table<"t">().with_key(2,[](auto const& row){require(row.v=="é界😊");}));
    require(db.get_table<"t">().with_key(3,[](auto const& row){require(row.v=="zcbZx" && row.n==2);}));
    require(db.get_table<"t">().with_key(4,[](auto const& row){require(row.v=="xZbcz");}));
    require(db.get_table<"t">().with_key(5,[](auto const& row){require(!row.v);}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
int main(int argc,char** argv) {
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    observed table;require(table.insert({1,"abcdef",2}));require(table.insert({2,"é界😊",3}));
    require(table.insert({3,std::nullopt,2}));require(table.insert({4,"abc",std::nullopt}));
    auto db=ctdb::sql::bind<C>(table);
    allocation_probe::scope allocations;
    if(script)std::println("CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,n INTEGER); INSERT INTO t VALUES(1,'abcdef',2),(2,'é界😊',3),(3,NULL,2),(4,'abc',NULL);");
    unsigned oracle_cases{};
    auto text=[&]<ctdb::sql::fixed_string SQL>(std::string_view expected) {
        ++oracle_cases;
        if(script) {std::println("\\echo CASE edit_{}\n{};",oracle_cases,SQL.view());return;}
        if(oracle)std::println("CASE edit_{}",oracle_cases);
        unsigned count{};require(Q<SQL>{}.execute(db,[&](auto const& row){++count;require(row.v==expected);if(oracle)std::println("{}",std::string_view(ctdb::sql::detail::unbox(row.v)));}));require(count==1);
    };
    text.template operator()<"SELECT overlay('abcdef' placing '45' from 4) AS v">("abc45f");
    text.template operator()<"SELECT overlay('abcdef' placing 'XX' from 3 for -1) AS v">("abXXbcdef");
    text.template operator()<"SELECT overlay('abc' placing 'X' from 99 for 0) AS v">("abcX");
    text.template operator()<"SELECT overlay(v placing 'X' from n for 1) AS v FROM t WHERE id=2">("é界X");
    text.template operator()<"SELECT replace('aaaaa','aa','xyz') AS v">("xyzxyza");
    text.template operator()<"SELECT replace('abc','','x') AS v">("abc");
    text.template operator()<"SELECT replace('é界é','é','😊') AS v">("😊界😊");
    text.template operator()<"SELECT translate('é界😊é','é界é','Z笑') AS v">("Z笑😊Z");
    text.template operator()<"SELECT translate('12345','134','a') AS v">("a25");
    text.template operator()<"SELECT reverse(v) AS v FROM t WHERE id=2">("😊界é");
    text.template operator()<"SELECT repeat(v,n) AS v FROM t WHERE id=2">("é界😊é界😊é界😊");
    text.template operator()<"SELECT repeat('ab',2+1) AS v">("ababab");
    text.template operator()<"SELECT repeat('',2147483647) AS v">("");
    text.template operator()<"SELECT lpad('é',4,'界😊') AS v">("界😊界é");
    text.template operator()<"SELECT rpad('é',4,'界😊') AS v">("é界😊界");
    text.template operator()<"SELECT lpad('é界😊',2) AS v">("é界");
    text.template operator()<"SELECT rpad('é',2147483647,'') AS v">("é");
    text.template operator()<"SELECT lpad('abc',-1) AS v">("");
    text.template operator()<"SELECT substring(overlay(v placing reverse('XY') from n for 1) from 2 for 4) AS v FROM t WHERE id=1">("YXcd");
    if(script || oracle) {require(oracle_cases==19);return 0;}
    auto null=[&]<ctdb::sql::fixed_string SQL> {
        unsigned count{};require(Q<SQL>{}.execute(db,[&](auto const& row){++count;require(!row.v);}));require(count==1);
    };
    null.template operator()<"SELECT overlay(v placing 'X' from 0 for NULL::INTEGER) AS v FROM t WHERE id=1">();
    null.template operator()<"SELECT repeat(v,n) AS v FROM t WHERE id=4">();
    null.template operator()<"SELECT reverse(v) AS v FROM t WHERE id=3">();
    null.template operator()<"SELECT replace('abc',NULL,'x') AS v">();
    null.template operator()<"SELECT translate('abc','a',NULL) AS v">();
    null.template operator()<"SELECT lpad('abc',5,NULL) AS v">();
    auto error=[&]<ctdb::sql::fixed_string SQL>(ctdb::error expected) {
        unsigned count{};auto const result=Q<SQL>{}.execute(db,[&](auto const&){++count;});
        require(!result && result.error()==expected && count==0);
    };
    error.template operator()<"SELECT overlay(v placing 'X' from n-2) FROM t WHERE id<=2">(ctdb::error::substring_error);
    error.template operator()<"SELECT overlay('abc' placing 'XY' from 2147483647)">(ctdb::error::numeric_overflow);
    error.template operator()<"SELECT repeat(v,100+n) FROM t">(ctdb::error::text_too_long);
    error.template operator()<"SELECT rpad(v,100) FROM t">(ctdb::error::text_too_long);
    error.template operator()<"SELECT repeat(v,n+100) FROM (SELECT id,v,n FROM t) d WHERE id=1">(ctdb::error::text_too_long);
    using Dynamic=Q<"SELECT overlay($1 placing $2 from $3 for $4) AS v">;
    unsigned count{};require(Dynamic{}.execute(db,{.p1="abc",.p2="Z",.p3=2,.p4=1},[&](auto const& row){++count;require(row.v=="aZc");}));require(count==1);
    using Repeat=Q<"SELECT repeat($1,$2) AS v">;
    count=0;require(Repeat{}.execute(db,{.p1="é",.p2=3},[&](auto const& row){++count;require(row.v=="ééé");}));require(count==1);
    count=0;auto const overflow=Repeat{}.execute(db,{.p1="é",.p2=33},[&](auto const&){++count;});
    require(!overflow && overflow.error()==ctdb::error::text_too_long && count==0);
    // Owned children stay alive through derived, set and multiply used CTE parents.
    text.template operator()<"SELECT v FROM (SELECT reverse(v) AS v FROM t WHERE id=2) d">("😊界é");
    text.template operator()<"SELECT v FROM (SELECT reverse(v) AS v FROM t WHERE id=2 UNION ALL SELECT 'later') d LIMIT 1">("😊界é");
    using Cached=Q<"WITH a AS (SELECT reverse(v) AS v,id FROM t WHERE id=2) SELECT l.v AS v FROM a l JOIN a r ON l.id=r.id ORDER BY l.v">;
    std::array<Cached::workspace_type,8> cached;count=0;
    require(Cached{}.execute(db,[&](auto const& row){++count;require(row.v=="😊界é");},cached));require(count==1);
    using Grouped=Q<"SELECT overlay(v placing 'X' from 2 for 1) AS a,overlay(v placing 'X' from 2 for 2) AS b,count(*) AS n FROM t WHERE id=1 GROUP BY overlay(v placing 'X' from 2 for 1),overlay(v placing 'X' from 2 for 2)">;
    std::array<Grouped::workspace_type,8> groups;count=0;
    require(Grouped{}.execute(db,[&](auto const& row){++count;require(row.a=="aXcdef" && row.b=="aXdef" && row.n==1);},groups));require(count==1);
    text.template operator()<"SELECT overlay(min(v) placing 'X' from 2 for sum(n)::INTEGER) AS v FROM t WHERE id=1 HAVING length(reverse(min(v)))=6">("aXdef");
    table.scans=table.probes=0;
    text.template operator()<"SELECT reverse(v) AS v FROM (SELECT id,v FROM t) d WHERE id=2">("😊界é");
    require(table.scans==0 && table.probes==2); // Checked expression preflight and publication both retain the PK.
    std::array<char,1> invalid{char(0xff)};require(table.replace(4,{4,std::string_view(invalid.data(),invalid.size()),std::nullopt}));
    error.template operator()<"SELECT reverse(v) FROM t">(ctdb::error::invalid_text_encoding);
    durable_edits();
    require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
}
