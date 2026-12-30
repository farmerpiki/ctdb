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
            else if constexpr(std::convertible_to<decltype(value),std::string_view>)std::print("{}",std::string_view(value));
            else std::print("{}",value);
        }
    }
    std::println("");
}
static_assert([] consteval {
    auto const program=ctdb::detail::compile_similar("a#\"%#\"c",{.enabled=true,.value='#'},true);
    return program && ctdb::detail::capture_similar("abc",ctdb::detail::view_similar(*program))=="b";
}());
void contracts(ctdb::table<T::row_type,32>& table);
void durable_contracts();
int pattern_probe() {
    using Probe=Q<"SELECT substring(v SIMILAR p ESCAPE e) AS hit FROM t">;
    ctdb::table<T::row_type,1> table;require(table.insert({1,"","",""}));
    auto db=ctdb::sql::bind<C>(table);
    std::string line;
    while(std::getline(std::cin,line)) {
        auto const first=line.find('\t'),last=line.find('\t',first+1);require(first!=line.npos && last!=line.npos);
        std::string_view text(line);
        auto nullable=[](std::string_view value)->std::optional<std::string_view> {return value=="\\N"?std::nullopt:std::optional(value);};
        require(table.replace(1,{1,nullable(text.substr(0,first)),nullable(text.substr(first+1,last-first-1)),nullable(text.substr(last+1))}));
        ctdb::status result;std::optional<ctdb::text_value<256>> value;
        {
            allocation_probe::scope allocations;
            result=Probe{}.execute(db,[&](auto const& row){if(row.hit)value.emplace(*row.hit);});
            require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
        }
        if(!result)std::println("{}",sqlstate(result.error()));
        else if(value)std::println("V{}",std::string_view(*value));
        else std::println("N");
    }
    return 0;
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--pattern-probe")return pattern_probe();
    bool const script=argc==2 && std::string_view(argv[1])=="--postgres-script";
    bool const oracle=argc==2 && std::string_view(argv[1])=="--postgres-expected";
    require(argc==1 || script || oracle);
    ctdb::table<T::row_type,32> table;
    require(table.insert({1,"abcdefg","a#\"(b_d)#\"%","#"}));
    require(table.insert({2,"abba","a*#\"%#\"a*","#"}));
    require(table.insert({3,"aé🙂b","a#\"_+#\"b","#"}));
    require(table.insert({4,"","%#\"%#\"%","#"}));
    require(table.insert({5,"miss","x#\"%#\"","#"}));
    require(table.insert({6,std::nullopt,"%","#"}));
    require(table.insert({7,"abc",std::nullopt,"#"}));
    require(table.insert({8,"abc","[",std::nullopt}));
    auto db=ctdb::sql::bind<C>(table);
    if(script)std::println(R"sql(CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT,p TEXT,e TEXT);
INSERT INTO t VALUES(1,'abcdefg','a#"(b_d)#"%','#'),(2,'abba','a*#"%#"a*','#'),(3,'aé🙂b','a#"_+#"b','#'),(4,'','%#"%#"%','#'),(5,'miss','x#"%#"','#'),(6,NULL,'%','#'),(7,'abc',NULL,'#'),(8,'abc','[',NULL);)sql");
    allocation_probe::scope allocations;std::size_t cases{};
    auto check=[&]<ctdb::sql::fixed_string SQL> {
        ++cases;bool const ordered=SQL.view().find("ORDER BY")!=std::string_view::npos;
        if(script || oracle)std::println("{}CASE {}capture_{}",script?"\\echo ":"",ordered?"ordered_":"",cases);
        if(script){std::println("{};",SQL.view());return;}
        std::array<typename Q<SQL>::workspace_type,Q<SQL>::scratch_capacity(64)> work;
        require(Q<SQL>{}.execute(db,[&](auto const& row){if(oracle)emit(row);},work));
    };
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a#"(b_d)#"%' ESCAPE '#') AS "bcd")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' FROM 'a#"(b_d)#"%' FOR '#') AS "bcd")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR '#"(b_d)#"%' ESCAPE '#') IS NULL AS "True")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR '%' ESCAPE NULL) IS NULL AS "True")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING(NULL SIMILAR '%' ESCAPE '#') IS NULL AS "True")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR NULL ESCAPE '#') IS NULL AS "True")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a#"%#"g' ESCAPE '#') AS "bcdef")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a*#"%#"g*' ESCAPE '#') AS "abcdefg")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a|b#"%#"g' ESCAPE '#') AS "bcdef")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a#"%#"x|g' ESCAPE '#') AS "bcdef")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a#"%|ab#"g' ESCAPE '#') AS "bcdef")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a#"%g' ESCAPE '#') AS "bcdefg")sql">();
    check.template operator()<R"sql(SELECT SUBSTRING('abcdefg' SIMILAR 'a%g' ESCAPE '#') AS "abcdefg")sql">();
    check.template operator()<R"sql(SELECT id,substring(v SIMILAR p ESCAPE e) AS hit FROM t ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id,substring(v FROM p FOR e) AS hit FROM t ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id,substring(v,p,e) AS hit FROM t ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id,substring(v SIMILAR p ESCAPE e) IS NULL AS missing FROM t ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT id FROM t WHERE substring(v SIMILAR p ESCAPE e)='bcd' ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT substring(v SIMILAR p ESCAPE e) AS hit,COUNT(*) AS n FROM t GROUP BY substring(v SIMILAR p ESCAPE e) HAVING COUNT(*)>0 ORDER BY hit NULLS FIRST)sql">();
    check.template operator()<R"sql(SELECT SUM(length(substring(v SIMILAR p ESCAPE e))) AS n,COUNT(*) FILTER(WHERE substring(v SIMILAR p ESCAPE e) IS NOT NULL) AS found FROM t)sql">();
    check.template operator()<R"sql(SELECT id,CASE WHEN substring(v SIMILAR p ESCAPE e) IS NULL THEN 'miss' ELSE upper(substring(v SIMILAR p ESCAPE e)) END AS hit FROM t ORDER BY id OFFSET 1 FETCH FIRST 4 ROWS ONLY)sql">();
    check.template operator()<R"sql(SELECT q.id,q.hit FROM (SELECT id,substring(v SIMILAR p ESCAPE e) AS hit FROM t) q WHERE hit IS NOT NULL ORDER BY q.id)sql">();
    check.template operator()<R"sql(SELECT q.id,q.hit FROM (SELECT id,substring(upper(v) SIMILAR upper(p) ESCAPE e) AS hit FROM t) q ORDER BY q.id)sql">();
    check.template operator()<R"sql(WITH captures AS (SELECT id,substring(v SIMILAR p ESCAPE e) AS hit FROM t) SELECT id,hit FROM captures WHERE hit IS NOT NULL ORDER BY id)sql">();
    check.template operator()<R"sql(SELECT a.id,substring(a.v SIMILAR b.p ESCAPE b.e) AS hit FROM t a JOIN t b ON a.id=b.id ORDER BY a.id)sql">();
    check.template operator()<R"sql(SELECT a.id,substring(b.v SIMILAR a.p ESCAPE a.e) AS hit FROM t a LEFT JOIN t b ON a.id=b.id AND b.id<3 ORDER BY a.id)sql">();
    check.template operator()<R"sql(SELECT substring(v SIMILAR p ESCAPE e) AS hit FROM t WHERE id<3 UNION ALL SELECT substring('XYZ' SIMILAR '%#"_#"%' ESCAPE '#'))sql">();
    check.template operator()<R"sql(SELECT substring(v SIMILAR p ESCAPE e) AS hit FROM t WHERE id<3 INTERSECT SELECT 'bcd')sql">();
    check.template operator()<R"sql(SELECT substring(v SIMILAR p ESCAPE e) AS hit FROM t WHERE id<3 EXCEPT SELECT 'bcd')sql">();
    check.template operator()<R"sql(SELECT substring(v SIMILAR p ESCAPE e) AS hit FROM (VALUES ('abcdefg','a#"%#"g','#'),('é🙂','_#"_#"','#')) q(v,p,e))sql">();
    check.template operator()<R"sql(SELECT substring('aaaa' SIMILAR '%#"a*?#"%' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abba' SIMILAR 'a*#"%#"a*' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('aaaa' SIMILAR '(a|aa)*#"(a|aa)*#"(a|aa)*' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('aaa' SIMILAR '%#"%#"%' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' SIMILAR 'a#"#"bc' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' SIMILAR '%#"_%#"%' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('aé🙂b' SIMILAR 'a🙂"_+🙂"b' ESCAPE '🙂') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('ab' SIMILAR '%#"[#"]*#"%' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' SIMILAR 'abc' ESCAPE '') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' SIMILAR 'abc#' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('A' SIMILAR '\x41' ESCAPE '\') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' FROM 2 FOR 1) AS positional,substring('abc',2,1) AS positional_call,substr('abc',2,1) AS substr_call)sql">();
    check.template operator()<R"sql(SELECT substring('12345' FROM '1#"_+#"5' FOR '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' FROM 2 FOR NULL) AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' SIMILAR '%' ESCAPE NULL) AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abc' SIMILAR NULL ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring(NULL SIMILAR '%' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring('abcdefg'||'' SIMILAR 'a#"(b_d)#"%' ESCAPE '#') AS hit)sql">();
    check.template operator()<R"sql(SELECT substring(v SIMILAR 'a#"'||'(b_d)'||'#"%' ESCAPE '#'||'') AS hit FROM t WHERE id=1)sql">();
    check.template operator()<R"sql(SELECT substring(v,p,e) AS hit,COUNT(*) AS n FROM t GROUP BY substring(v FROM p FOR e) ORDER BY hit NULLS FIRST)sql">();
    check.template operator()<R"sql(SELECT substring('abc',NULL,2) AS numeric_null,substring('abc',NULL,NULL) AS pattern_null,substring('abc','2','1') AS text_overload)sql">();
    check.template operator()<R"sql(SELECT substring('abc','2',1) AS first_unknown,substring('abc',2,'1') AS second_unknown)sql">();
    check.template operator()<R"sql(SELECT substring(CHAR(6) 'abc   ' SIMILAR '%' ESCAPE '#') AS char_input,substring(VARCHAR(8) 'é🙂' SIMILAR '%#"_#"%' ESCAPE '#') AS varchar_input)sql">();
    if(!script && !oracle){contracts(table);durable_contracts();}
    if(!script)require(allocation_probe::observed.cpp_allocations==0 && allocation_probe::observed.c_allocations==0);
    require(cases==53);
}
void contracts(ctdb::table<T::row_type,32>& table) {
    auto db=ctdb::sql::bind<C>(table);
    using Params=Q<"SELECT substring(v SIMILAR $1 ESCAPE $2) AS hit FROM t WHERE id=1">;
    using Borrowed=Q<R"sql(SELECT substring(v SIMILAR 'a#"(b_d)#"%' ESCAPE '#') AS hit FROM t WHERE id=1)sql">;
    static_assert(Params::uses_primary_key_lookup && Borrowed::uses_primary_key_lookup);
    static_assert(std::same_as<decltype(Params::parameters::p1),std::optional<std::string_view>>);
    static_assert(std::same_as<decltype(Q<"SELECT substring($1,$2,$3) AS hit">::parameters::p2),std::optional<std::string_view>>);
    static_assert(std::same_as<decltype(Q<"SELECT substr($1,$2,$3) AS hit">::parameters::p2),std::optional<std::int32_t>>);
    std::string_view source;require(table.with_key(1,[&](auto const& row){source=*row.v;}));
    require(Borrowed{}.execute(db,[&](auto const& row){require(row.hit=="bcd" && row.hit->data()==source.data()+1);}));
    require(Params{}.execute(db,{.p1="%#\"%#\"%",.p2="#"},[&](auto const& row){require(row.hit=="abcdefg");}));
    require(Params{}.execute(db,{.p1="a#\"#\"%",.p2="#"},[&](auto const& row){require(row.hit && row.hit->empty() && row.hit->data()==source.data()+1);}));
    require(Params{}.execute(db,{.p1="x%",.p2="#"},[](auto const& row){require(!row.hit);}));
    auto error=[&](std::string_view pattern,std::string_view escape,ctdb::error expected) {
        auto const result=Params{}.execute(db,{.p1=pattern,.p2=escape},[](auto const&){require(false);});
        require(!result && result.error()==expected);
    };
    error("[","#",ctdb::error::invalid_regular_expression);
    error("%","xx",ctdb::error::invalid_pattern);
    error("#\"#\"#\"","#",ctdb::error::invalid_escape_usage);
    error("a{300}","#",ctdb::error::invalid_regular_expression);
    auto const separators=ctdb::detail::compile_similar("#\"#\"#\"",{.enabled=true,.value='#'});
    require(!separators && separators.error()==ctdb::error::invalid_escape_usage);
    error(std::string_view("\x80",1),"#",ctdb::error::invalid_text_encoding);
    require(table.insert({20,"abc","[","#"}));
    using All=Q<"SELECT substring(v SIMILAR p ESCAPE e) AS hit FROM t ORDER BY id">;
    std::array<All::workspace_type,32> work;
    auto const late=All{}.execute(db,[](auto const&){require(false);},work);
    require(!late && late.error()==ctdb::error::invalid_regular_expression);require(table.erase(20));
    using BadCount=Q<"SELECT substring(v,'x',1) AS hit FROM t">;
    auto const count=BadCount{}.execute(db,[](auto const&){require(false);});
    require(!count && count.error()==ctdb::error::invalid_text_representation);
    using Computed=Q<R"sql(SELECT substring(upper(v) SIMILAR 'A#"(B_D)#"%' ESCAPE '#') AS hit FROM t WHERE id=1)sql">;
    require(Computed{}.execute(db,[](auto const& row){require(row.hit=="BCD");}));
    using BorrowedDynamic=Q<R"sql(SELECT substring(v SIMILAR 'a#"'||'(b_d)'||'#"%' ESCAPE '#'||'') AS hit FROM t WHERE id=1)sql">;
    require(BorrowedDynamic{}.execute(db,[&](auto const& row){require(row.hit=="bcd" && row.hit->data()==source.data()+1);}));
    using Empty=Q<R"sql(SELECT substring(v SIMILAR '%#"%#"%' ESCAPE '#') AS hit FROM t WHERE id=4)sql">;
    require(Empty{}.execute(db,[](auto const& row){require(row.hit && row.hit->empty());}));
    std::array<char,192> subject;std::ranges::fill(subject,'a');
    auto const program=ctdb::detail::compile_similar("(a|aa)*#\"(a|aa)*#\"(a|aa)*",{.enabled=true,.value='#'},true);require(program);
    auto const captured=ctdb::detail::capture_similar(std::string_view(subject.data(),subject.size()),ctdb::detail::view_similar(*program));
    require(captured && captured->size()==subject.size());
    auto const long_literal=ctdb::detail::capture_similar_pattern(std::string_view(subject.data(),subject.size()),std::string_view(subject.data(),subject.size()),{});
    require(long_literal && *long_literal && (*long_literal)->size()==subject.size());
}
void durable_contracts() {
    using D=ctdb::sql::create_table<"CREATE TABLE items(id INTEGER PRIMARY KEY,v TEXT,p TEXT,e TEXT,capture TEXT)",64>;
    using Schema=ctdb::sql::catalog<D>;
    char directory[]="/dev/shm/ctdb-capture-XXXXXX";require(::mkdtemp(directory));
    std::array<char,256> path;require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    ctdb::transactional_database<Schema,8192,16> db(ctdb::wal_options{.preallocate_bytes=65536});
    require(db.create(path.data()));require(db.begin());
    require(db.insert<"items">({1,"abcdefg","a#\"(b_d)#\"%","#",std::nullopt}));
    require(db.insert<"items">({2,"é🙂","_#\"_#\"","#",std::nullopt}));
    require(db.insert<"items">({3,"abc","[","#",std::nullopt}));require(db.commit());
    auto const sequence=db.committed_sequence();
    using Bad=ctdb::sql::statement<"UPDATE items SET capture=substring(v SIMILAR p ESCAPE e) RETURNING id,capture",Schema>;
    Bad::workspace<16> bad_work;
    auto const bad=Bad{}.execute(db,{},bad_work,[](auto const&){require(false);});
    require(!bad && bad.error().record==ctdb::error::invalid_regular_expression);
    require(db.committed_sequence()==sequence);
    db.get_table<"items">().for_each([](auto const& row){require(!row.capture);} );
    using Good=ctdb::sql::statement<"WITH changed AS (UPDATE items SET capture=substring(v SIMILAR p ESCAPE e) WHERE id<3 RETURNING id,capture) SELECT id,capture FROM changed ORDER BY id",Schema>;
    Good::workspace<16> work;unsigned rows{};
    require(Good{}.execute(db,{},work,[&](auto const& row){++rows;require(row.id==static_cast<int>(rows));require(row.capture==(row.id==1?"bcd":"🙂"));}));require(rows==2);
    using Delete=ctdb::sql::statement<"DELETE FROM items WHERE id=3 RETURNING substring(v SIMILAR '%' ESCAPE '#') AS capture",Schema>;
    Delete::workspace<16> deletion;rows=0;
    require(Delete{}.execute(db,{},deletion,[&](auto const& row){++rows;require(row.capture=="abc");}));require(rows==1);
    using Insert=ctdb::sql::statement<"INSERT INTO items(id,v,p,e,capture) SELECT id+10,v,p,e,substring(v SIMILAR p ESCAPE e) FROM items RETURNING id,capture",Schema>;
    Insert::workspace<16> insertion;rows=0;
    require(Insert{}.execute(db,{},insertion,[&](auto const& row){++rows;require(row.capture=="bcd" || row.capture=="🙂");}));require(rows==2);
    require(db.compact());require(db.close());require(db.open(path.data()));require(db.get_table<"items">().size()==4);
    require(db.get_table<"items">().with_key(1,[](auto const& row){require(row.capture=="bcd");}));
    require(db.get_table<"items">().with_key(12,[](auto const& row){require(row.capture=="🙂");}));
    require(db.close());require(::unlink(path.data())==0);require(::rmdir(directory)==0);
}
