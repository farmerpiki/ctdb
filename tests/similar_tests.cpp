#ifndef CTDB_USE_MODULES
#include <iostream>
#endif
#include <ctdb/api.hpp>
#include "allocation_probe.hpp"
#include "upstream/support.hpp"
using T=ctdb::sql::create_table<"CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,p TEXT,e TEXT)",256>;
using C=ctdb::sql::catalog<T>;
template<ctdb::sql::fixed_string SQL>using Q=ctdb::sql::query<SQL,C>;
void emit(auto const& row) {
    bool first=true;
    template for(constexpr auto member:std::define_static_array(ctdb::detail::members<std::remove_cvref_t<decltype(row)>>())) {
        if(!first)std::print("|");
        first=false;
        auto const& field=row.[:member:];
        if(ctdb::sql::detail::present(field)) {
            auto const& value=ctdb::sql::detail::unbox(field);
            if constexpr(std::same_as<std::remove_cvref_t<decltype(value)>,bool>)std::print("{}",value?"t":"f");
            else std::print("{}",value);
        }
    }
    std::println("");
}
void contracts(ctdb::table<T::row_type,64>& table);
void durable_contracts();
int pattern_probe() {
    using Probe=Q<"SELECT v SIMILAR TO p ESCAPE e AS hit FROM t">;
    ctdb::table<T::row_type,1> table;require(table.insert({1,"","",""}));
    auto db=ctdb::sql::bind<C>(table);
    std::string line;
    while(std::getline(std::cin,line)) {
        auto const first=line.find('\t'),last=line.find('\t',first+1);require(first!=line.npos && last!=line.npos);
        std::string_view text(line);
        require(table.replace(1,{1,text.substr(0,first),text.substr(first+1,last-first-1),text.substr(last+1)}));
        bool value{};ctdb::status result;
        {
            allocation_probe::scope allocations;
            result=Probe{}.execute(db,[&](auto const& row){value=row.hit==true;});
            require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
        if(result)std::println("{}",value?"t":"f");
        else std::println("{}",sqlstate(result.error()));
    }
    return 0;
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--pattern-probe")return pattern_probe();
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    ctdb::table<T::row_type,64> table;
    require(table.insert({1,"abcdefg","_bcd%","\\"}));
    require(table.insert({2,"abcdefg","bcd%","\\"}));
    require(table.insert({3,"abcd%","_bcd#%","#"}));
    require(table.insert({4,"abcd\\efg","_bcd\\%",""}));
    require(table.insert({5,"🙂é","__","\\"}));
    require(table.insert({6,"🙂é","[🙂é]+","\\"}));
    require(table.insert({7,"","(a?)*","\\"}));
    require(table.insert({8,"abc","(a|ab)*c","\\"}));
    require(table.insert({9,"abbbc","ab{2,4}c","\\"}));
    require(table.insert({10,"ac","ab{0}c","\\"}));
    require(table.insert({11,"abbbc","ab{2,}c","\\"}));
    require(table.insert({12,"abc","ab?c","\\"}));
    require(table.insert({13,"abbc","ab+c","\\"}));
    require(table.insert({14,"a.b","$|a.b","\\"}));
    require(table.insert({15,"a.b","a.b","\\"}));
    require(table.insert({16,"a$b","a$b","\\"}));
    require(table.insert({17,"a^b","a^b","\\"}));
    require(table.insert({18,"12_","[\\d_]+","\\"}));
    require(table.insert({19,"12","\\d+","\\"}));
    require(table.insert({20,"ab_1","\\w+","\\"}));
    require(table.insert({21,"é🙂","\\W+","\\"}));
    require(table.insert({22,"é🙂","\\D+","\\"}));
    require(table.insert({23,"abc","[[:alpha:]]+","\\"}));
    require(table.insert({24,"09AF","[[:xdigit:]]+","\\"}));
    require(table.insert({25,"AZ","[[:upper:]]+","\\"}));
    require(table.insert({26,"09","[[:digit:]]+","\\"}));
    require(table.insert({27,"a-z","[a-z-]+","\\"}));
    require(table.insert({28,"]","[]]","\\"}));
    require(table.insert({29,"x","[^]]","\\"}));
    require(table.insert({30,"^","[^^]","\\"}));
    require(table.insert({31,"a","[^^]","\\"}));
    require(table.insert({32,"%","[%]","\\"}));
    require(table.insert({33,"_","[_]","\\"}));
    require(table.insert({34,"(","[(]","\\"}));
    require(table.insert({35,"\n\t","[[:space:]]+","\\"}));
    require(table.insert({36,"a%b","a!%b","!"}));
    require(table.insert({37,"a_b","a🙂_b","🙂"}));
    require(table.insert({38,"ab","a|bc","\\"}));
    require(table.insert({39,"abc","a|bc","\\"}));
    require(table.insert({40,"abc","(ab|a)c","\\"}));
    require(table.insert({41,"","a|","\\"}));
    require(table.insert({42,"abab","(ab){2}","\\"}));
    require(table.insert({43,"abc","(a|b)*c","\\"}));
    require(table.insert({44,"a","[[:punct:]]","\\"}));
    require(table.insert({45,"!","[[:punct:]]","\\"}));
    require(table.insert({46,"a",std::nullopt,"\\"}));
    require(table.insert({47,std::nullopt,"a","\\"}));
    require(table.insert({48,"a","a",std::nullopt}));
    require(table.insert({49,"abcdef","%c%","\\"}));
    require(table.insert({50,"ab","a**b",std::nullopt}));
    if(script)std::println("{}",R"sql(CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,p TEXT,e TEXT); INSERT INTO t VALUES(1,'abcdefg','_bcd%','\'),(2,'abcdefg','bcd%','\'),(3,'abcd%','_bcd#%','#'),(4,'abcd\efg','_bcd\%',''),(5,'🙂é','__','\'),(6,'🙂é','[🙂é]+','\'),(7,'','(a?)*','\'),(8,'abc','(a|ab)*c','\'),(9,'abbbc','ab{2,4}c','\'),(10,'ac','ab{0}c','\'),(11,'abbbc','ab{2,}c','\'),(12,'abc','ab?c','\'),(13,'abbc','ab+c','\'),(14,'a.b','$|a.b','\'),(15,'a.b','a.b','\'),(16,'a$b','a$b','\'),(17,'a^b','a^b','\'),(18,'12_','[\d_]+','\'),(19,'12','\d+','\'),(20,'ab_1','\w+','\'),(21,'é🙂','\W+','\'),(22,'é🙂','\D+','\'),(23,'abc','[[:alpha:]]+','\'),(24,'09AF','[[:xdigit:]]+','\'),(25,'AZ','[[:upper:]]+','\'),(26,'09','[[:digit:]]+','\'),(27,'a-z','[a-z-]+','\'),(28,']','[]]','\'),(29,'x','[^]]','\'),(30,'^','[^^]','\'),(31,'a','[^^]','\'),(32,'%','[%]','\'),(33,'_','[_]','\'),(34,'(','[(]','\'),(35,'
	','[[:space:]]+','\'),(36,'a%b','a!%b','!'),(37,'a_b','a🙂_b','🙂'),(38,'ab','a|bc','\'),(39,'abc','a|bc','\'),(40,'abc','(ab|a)c','\'),(41,'','a|','\'),(42,'abab','(ab){2}','\'),(43,'abc','(a|b)*c','\'),(44,'a','[[:punct:]]','\'),(45,'!','[[:punct:]]','\'),(46,'a',NULL,'\'),(47,NULL,'a','\'),(48,'a','a',NULL),(49,'abcdef','%c%','\'),(50,'ab','a**b',NULL);)sql");
    auto db=ctdb::sql::bind<C>(table);unsigned cases{};
    allocation_probe::scope allocations;
    auto check=[&]<ctdb::sql::fixed_string SQL>() {
        ++cases;
        auto const label=SQL.view().find("ORDER BY")!=std::string_view::npos?"ordered_similar_":"similar_";
        if(script){std::println("\\echo CASE {}{}\n{};",label,cases,SQL.view());return;}
        if(oracle)std::println("CASE {}{}",label,cases);
        std::array<typename Q<SQL>::workspace_type,Q<SQL>::scratch_capacity(128)> work;
        auto const result=Q<SQL>{}.execute(db,[&](auto const& row){if(oracle)emit(row);},work);
        if(!result)std::println(stderr,"similar case {} error {}",cases,static_cast<int>(result.error()));
        require(result);
    };
    check.template operator()<R"sql(SELECT id,v SIMILAR TO p ESCAPE e AS hit,v NOT SIMILAR TO p ESCAPE e AS miss FROM t ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE v SIMILAR TO p ESCAPE e ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE NOT (v SIMILAR TO p ESCAPE e) ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE v NOT SIMILAR TO p ESCAPE e ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT COUNT(*) FILTER(WHERE v SIMILAR TO p ESCAPE e),COUNT(*) FILTER(WHERE v NOT SIMILAR TO p ESCAPE e) FROM t)sql">();
    check.template operator()<R"sql(SELECT v SIMILAR TO p ESCAPE e AS hit,COUNT(*) FROM t GROUP BY v SIMILAR TO p ESCAPE e ORDER BY hit)sql">();
    check.template operator()<R"sql(SELECT COUNT(*) FROM t HAVING 'abc' SIMILAR TO 'a%')sql">();
    check.template operator()<R"sql(SELECT id FROM t ORDER BY id LIMIT CASE WHEN 'abc' SIMILAR TO 'a%' THEN 2 ELSE 1 END)sql">();
    check.template operator()<R"sql(SELECT id FROM (SELECT id,v SIMILAR TO p ESCAPE e AS hit FROM t) q WHERE hit ORDER BY id)sql">();
    check.template operator()<R"sql(WITH q AS (SELECT id,v SIMILAR TO p ESCAPE e AS hit FROM t) SELECT id FROM q WHERE hit ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT a.id,b.id FROM t a JOIN t b ON a.id=b.id AND a.v SIMILAR TO b.p ESCAPE b.e ORDER BY a.id,b.id)sql">();
    check.template operator()<R"sql(SELECT a.id,b.id FROM t a LEFT JOIN t b ON a.id=b.id AND a.v SIMILAR TO b.p ESCAPE b.e ORDER BY a.id,b.id)sql">();
    check.template operator()<R"sql(SELECT 'abc' SIMILAR TO '(ab|a)c', 'abc' NOT SIMILAR TO '(ab|a)c')sql">();
    check.template operator()<R"sql(SELECT 'abc' SIMILAR TO 'abc' ESCAPE NULL,NULL SIMILAR TO 'a%', 'abc' SIMILAR TO NULL)sql">();
    check.template operator()<R"sql(SELECT 'é🙂' SIMILAR TO '__','é🙂' SIMILAR TO '[é🙂]+')sql">();
    check.template operator()<R"sql(SELECT '' SIMILAR TO '(a?)*','aaaa' SIMILAR TO '(a|aa)*','b' SIMILAR TO '(a?)*')sql">();
    check.template operator()<R"sql(SELECT 'abcd' SIMILAR TO 'ab{1,2}cd','abbbcd' SIMILAR TO 'ab{1,2}cd','acd' SIMILAR TO 'ab{0}cd')sql">();
    check.template operator()<R"sql(SELECT 'ab' SIMILAR TO 'a|bc','abc' SIMILAR TO 'a|bc')sql">();
    check.template operator()<R"sql(SELECT '.' SIMILAR TO '.','$' SIMILAR TO '$','^' SIMILAR TO '^')sql">();
    check.template operator()<R"sql(SELECT 'foo' SIMILAR TO 'f[[:alpha:]]+','123' SIMILAR TO '[[:digit:]]+')sql">();
    check.template operator()<R"sql(SELECT 'a%b' SIMILAR TO 'a!%b' ESCAPE '!','a_b' SIMILAR TO 'a🙂_b' ESCAPE '🙂')sql">();
    check.template operator()<R"sql(SELECT 'a|b' SIMILAR TO 'a!|b' ESCAPE '!')sql">();
    check.template operator()<R"sql(SELECT '[x]' SIMILAR TO '![x!]' ESCAPE '!')sql">();
    check.template operator()<R"sql(SELECT '12_' SIMILAR TO '[\d_]+','🙂' SIMILAR TO '\W')sql">();
    check.template operator()<R"sql(VALUES ('abc' SIMILAR TO 'a%'),('abc' NOT SIMILAR TO 'a%'),(NULL SIMILAR TO 'a%'))sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE v SIMILAR TO '%' ESCAPE '' ORDER BY id FETCH FIRST 3 ROWS ONLY)sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE v SIMILAR TO '[[:alpha:]]%' AND id<20 ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE v SIMILAR TO 'a%' UNION SELECT id FROM t WHERE v SIMILAR TO 'b%' ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE v NOT SIMILAR TO 'a%' INTERSECT SELECT id FROM t WHERE v SIMILAR TO '%' ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT hit,grouping(hit),COUNT(*) FROM (SELECT v SIMILAR TO p ESCAPE e AS hit FROM t) q GROUP BY ROLLUP(hit) ORDER BY hit,2)sql">();
    check.template operator()<R"sql(SELECT 'ax' SIMILAR TO 'a|b#"x' ESCAPE '#','bx' SIMILAR TO 'a|b#"x' ESCAPE '#')sql">();
    check.template operator()<R"sql(SELECT 'abx' SIMILAR TO 'a#"b#"x' ESCAPE '#','ab' SIMILAR TO 'a#"b#"x' ESCAPE '#')sql">();
    check.template operator()<R"sql(SELECT 'abc' SIMILAR TO 'abc\','abc' SIMILAR TO 'abc%' ESCAPE '%')sql">();
    check.template operator()<R"sql(SELECT 'aaaa' SIMILAR TO 'a*?','ab' SIMILAR TO 'ab??')sql">();
    check.template operator()<R"sql(SELECT 'a{b}' SIMILAR TO 'a{b}','a*' SIMILAR TO 'a**' ESCAPE '*','a|b' SIMILAR TO 'a||b' ESCAPE '|')sql">();
    check.template operator()<R"sql(SELECT 'A' SIMILAR TO '\x41','a' SIMILAR TO '\u0061','🙂' SIMILAR TO '\U0001F642','A' SIMILAR TO '\101')sql">();
    if(!script && !oracle){contracts(table);durable_contracts();}
    if(!script)require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    require(cases==36);
}
void contracts(ctdb::table<T::row_type,64>& table) {
    auto db=ctdb::sql::bind<C>(table);
    using Params=Q<"SELECT id FROM t WHERE id=1 AND v SIMILAR TO $1 ESCAPE $2">;
    static_assert(Params::uses_primary_key_lookup);
    std::size_t seen{};
    require(Params{}.execute(db,{.p1="(abc|x)%",.p2="\\"},[&](auto const& row){++seen;require(row.id==1);}));require(seen==1);
    auto const bad=Params{}.execute(db,{.p1="[",.p2="\\"},[](auto const&){require(false);});
    require(!bad && bad.error()==ctdb::error::invalid_regular_expression);
    auto const escape=Params{}.execute(db,{.p1="a%",.p2="xx"},[](auto const&){require(false);});
    require(!escape && escape.error()==ctdb::error::invalid_pattern);
    auto const encoding=Params{}.execute(db,{.p1=std::string_view("\x80",1),.p2="\\"},[](auto const&){require(false);});
    require(!encoding && encoding.error()==ctdb::error::invalid_text_encoding);
    require(table.insert({60,"abc","[","\\"}));
    using Rows=Q<"SELECT id,v SIMILAR TO p ESCAPE e AS hit FROM t ORDER BY id">;
    std::array<Rows::workspace_type,64> work;
    auto const late=Rows{}.execute(db,[](auto const&){require(false);},work);
    require(!late && late.error()==ctdb::error::invalid_regular_expression);
    require(table.erase(60));
    std::array<char,192> subject;std::ranges::fill(subject,'a');subject.back()='b';
    auto const automaton=ctdb::detail::compile_similar("(a|aa)*");require(automaton);
    require(!ctdb::detail::match_similar(std::string_view(subject.data(),subject.size()),ctdb::detail::view_similar(*automaton)));
    auto const empty=ctdb::detail::compile_similar("(a?)*");require(empty);
    require(ctdb::detail::match_similar("",ctdb::detail::view_similar(*empty)));
    require(!ctdb::detail::compile_similar("a{300}"));
    require(!ctdb::detail::compile_similar("((((a{254}){254}){254}){254}){254}"));
}
void durable_contracts() {
    using D=ctdb::sql::create_table<"CREATE TABLE items(id INTEGER PRIMARY KEY,v TEXT,p TEXT,hit BOOLEAN)",64>;
    using Schema=ctdb::sql::catalog<D>;
    char directory[]="/dev/shm/ctdb-similar-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    ctdb::transactional_database<Schema,8192,16> db(ctdb::wal_options{.preallocate_bytes=65536});
    require(db.create(path.data()));require(db.begin());
    require(db.insert<"items">({1,"abc","a%",false}));
    require(db.insert<"items">({2,"xyz","x%",false}));
    require(db.insert<"items">({3,"abc","[",false}));require(db.commit());
    auto const sequence=db.committed_sequence();
    using Bad=ctdb::sql::statement<"UPDATE items SET hit=v SIMILAR TO p RETURNING id,hit",Schema>;
    Bad::workspace<16> bad_work;
    auto const bad=Bad{}.execute(db,{},bad_work,[](auto const&){require(false);});
    require(!bad && bad.error().record==ctdb::error::invalid_regular_expression);
    require(db.committed_sequence()==sequence);
    db.get_table<"items">().for_each([](auto const& row){require(row.hit==false);});
    using Good=ctdb::sql::statement<"WITH changed AS (UPDATE items SET hit=v SIMILAR TO p WHERE id<3 RETURNING id,hit) SELECT id FROM changed WHERE hit ORDER BY id",Schema>;
    Good::workspace<16> work;unsigned rows{};
    require(Good{}.execute(db,{},work,[&](auto const& row){++rows;require(row.id==static_cast<int>(rows));}));require(rows==2);
    using Delete=ctdb::sql::statement<"DELETE FROM items WHERE id=3 RETURNING v NOT SIMILAR TO 'x%' AS hit",Schema>;
    Delete::workspace<16> deletion;rows=0;
    require(Delete{}.execute(db,{},deletion,[&](auto const& row){++rows;require(row.hit==true);}));require(rows==1);
    using Insert=ctdb::sql::statement<"INSERT INTO items(id,v,p) SELECT id+10,v,p FROM items WHERE v SIMILAR TO p RETURNING id,v SIMILAR TO p AS hit",Schema>;
    Insert::workspace<16> insertion;rows=0;
    require(Insert{}.execute(db,{},insertion,[&](auto const& row){++rows;require(row.hit==true);}));require(rows==2);
    require(db.compact());require(db.close());require(db.open(path.data()));
    require(db.get_table<"items">().size()==4);
    require(db.get_table<"items">().with_key(1,[](auto const& row){require(row.hit==true);}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
